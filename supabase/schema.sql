-- Suivi en ligne de MySmartPool, à exécuter dans un projet Supabase vide
create schema if not exists prive;
revoke all on schema prive from public, anon, authenticated;

create table prive.bassins (
  id smallint generated always as identity primary key,
  nom text not null,
  code_sha256 bytea not null unique,          -- empreinte du code de suivi, jamais le code
  cree_le timestamptz not null default now(),
  vu_le timestamptz, reste real[], auto boolean, firmware text
);
-- Moyennes sur 10 minutes. drapeaux : 1 sonde pH en défaut, 2 sonde Redox en défaut, 4 étalonnage
create table prive.mesures (
  bassin smallint not null references prive.bassins(id) on delete cascade,
  ts timestamptz not null, ph real, redox smallint, eau real, drapeaux smallint not null default 0,
  primary key (bassin, ts)
);
-- pompe : 0 pH-, 1 pH+, 2 chlore. genre : 0 automatique, 1 manuelle, 2 bidon rempli
create table prive.injections (
  bassin smallint not null references prive.bassins(id) on delete cascade,
  ts timestamptz not null, pompe smallint not null check (pompe between 0 and 2),
  ml real not null, secondes real not null, genre smallint not null default 0,
  primary key (bassin, ts, pompe, genre)
);
alter table prive.bassins enable row level security;
alter table prive.mesures enable row level security;
alter table prive.injections enable row level security;

-- Ligne échangée : [ts unix, pH x100, Redox, eau x10, drapeaux]
-- drapeau 8 = injection : pompe = bits 4-5, 64 = manuelle, 128 = bidon rempli ; Redox = mL x10 (remplissage : mL / 10), eau = secondes x10
create function public.msp_envoi(p_code text, p_lignes jsonb, p_etat jsonb default null) returns integer
language plpgsql security definer set search_path = '' as $$
declare b smallint; n integer;
begin
  select id into b from prive.bassins where code_sha256 = sha256(convert_to(p_code, 'UTF8'));
  if b is null then raise exception 'code inconnu' using errcode = '28000'; end if;
  if jsonb_typeof(p_lignes) <> 'array' or jsonb_array_length(p_lignes) > 200 then raise exception 'lignes invalides' using errcode = '22023'; end if;
  with l as materialized (
    select to_timestamp((e->>0)::bigint) ts, (e->>1)::int ph, (e->>2)::int rx, (e->>3)::int t, (e->>4)::int f
    from jsonb_array_elements(p_lignes) e
    where (e->>0)::bigint between 1700000000 and extract(epoch from now())::bigint + 86400
  ), m as (
    insert into prive.mesures select b, ts, ph / 100.0, rx, t / 10.0, f & 7 from l where f & 8 = 0 on conflict do nothing
  )
  insert into prive.injections
    select b, ts, (f >> 4) & 3, case when f & 128 > 0 then rx * 10.0 else rx / 10.0 end, coalesce(t, 0) / 10.0, case when f & 128 > 0 then 2 when f & 64 > 0 then 1 else 0 end
    from l where f & 8 > 0 and (f >> 4) & 3 < 3 and rx is not null on conflict do nothing;
  n := jsonb_array_length(p_lignes);
  update prive.bassins set vu_le = now(),
    reste = case when jsonb_typeof(p_etat->'rem') = 'array' then array(select v::real from jsonb_array_elements_text(p_etat->'rem') v limit 3) else reste end,
    auto = coalesce((p_etat->>'auto')::boolean, auto), firmware = coalesce(left(p_etat->>'fw', 20), firmware)
  where id = b;
  return n;
end $$;

create function public.msp_lecture(p_code text, p_depuis bigint default 0) returns jsonb
language plpgsql stable security definer set search_path = '' as $$
declare r prive.bassins; o jsonb;
begin
  select * into r from prive.bassins where code_sha256 = sha256(convert_to(p_code, 'UTF8'));
  if r.id is null then raise exception 'code inconnu' using errcode = '28000'; end if;
  with l as (
    (select extract(epoch from ts)::bigint t, jsonb_build_array(extract(epoch from ts)::bigint, round((ph * 100)::numeric), redox, round((eau * 10)::numeric), drapeaux) j
      from prive.mesures where bassin = r.id and ts >= to_timestamp(p_depuis) order by ts limit 5000)
    union all
    (select extract(epoch from ts)::bigint, jsonb_build_array(extract(epoch from ts)::bigint, null, round((case when genre = 2 then ml / 10 else ml * 10 end)::numeric), round((secondes * 10)::numeric), 8 + pompe * 16 + case genre when 1 then 64 when 2 then 128 else 0 end)
      from prive.injections where bassin = r.id and ts >= to_timestamp(p_depuis) order by ts limit 5000)
  ), p as (select * from l order by t limit 5000)
  select jsonb_build_object('lignes', coalesce(jsonb_agg(j order by t), '[]'::jsonb), 'suite', count(*) = 5000,
    'vu', extract(epoch from r.vu_le)::bigint, 'rem', r.reste, 'auto', r.auto, 'fw', r.firmware) into o from p;
  return o;
end $$;
revoke all on function public.msp_envoi(text, jsonb, jsonb), public.msp_lecture(text, bigint) from public, authenticated;
grant execute on function public.msp_envoi(text, jsonb, jsonb), public.msp_lecture(text, bigint) to anon;
