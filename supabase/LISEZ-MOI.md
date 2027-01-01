Base du suivi en ligne : trois tables dans un schéma privé, et deux fonctions appelées avec le code du bassin.
`schema.sql` recrée tout dans un projet Supabase vide. Seule l'empreinte SHA-256 du code est enregistrée :

    insert into prive.bassins (nom, code_sha256) values ('Ma piscine', sha256('LE-CODE'::bytea));
