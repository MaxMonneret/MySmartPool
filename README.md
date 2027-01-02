# MySmartPool 3

Régulation de piscine à monter soi-même : une carte ESP32 (ou un Arduino Nano avec un module HM-10) mesure le pH, le Redox et la température, pilote trois pompes doseuses et parle à une appli Android en Bluetooth ou, avec l’ESP32, par le Wi-Fi de la maison. Alertes dans l’appli, par notification (ntfy), par email, et par SMS avec la carte 4G LILYGO T-Call A7670E (ou une ligne Free Mobile). Statistiques de consommation, de coût et de qualité de l’eau, avec suivi en ligne facultatif.

## [Installer l'appli Android](https://maxmonneret.github.io/MySmartPool/)

Android 7 ou plus récent. Ouvre le lien sur le téléphone, autorise l'installation, puis **Connecter la carte > Essayer la démo** pour découvrir l'appli sans matériel.

<p><img src="docs/ecran-bassin.png" width="230" alt="Écran Accueil"> <img src="docs/ecran-historique.png" width="230" alt="Écran Historique"> <img src="docs/ecran-parametres.png" width="230" alt="Écran Paramètres"></p>

## Contenu

- [`docs/Guide_montage_et_essais.pdf`](docs/Guide_montage_et_essais.pdf) : montage illustré pas à pas, essais à cocher, produits
- [`docs/Dossier_MySmartPool.pdf`](docs/Dossier_MySmartPool.pdf) : dossier technique et dépannage
- [`firmware/MySmartPool_v3`](firmware/MySmartPool_v3) : code pour ESP32 DevKit, Arduino Nano ESP32 ou TTGO T-Call V1.3 ([câblage](schemas/schema_tcall.png), enlever les barres devant `#define CARTE_TCALL`)
- Version 4G : même code, enlever les barres devant `#define CARTE_4G_V11` ou `CARTE_4G_V10` selon la carte ([câblage](schemas/schema_4g_a7670e.png), guide pages 17 et 18)
- [`firmware/MySmartPool_Nano`](firmware/MySmartPool_Nano) : code pour Arduino Nano classique + HM-10 ([câblage](schemas/schema_nano_hm10.png))
- [`supabase/`](supabase) : base du suivi en ligne (facultatif), la carte y envoie mesures et injections, sans jamais en recevoir d'ordre
- [`schemas/`](schemas) : câblage de la carte, des pompes et du bassin
- [`boitiers-3d/`](boitiers-3d) : boîtier tout en un à imprimer, STL numérotés dans l’ordre et STEP
- [`decoupe-laser/`](decoupe-laser) : DXF et SVG pour réutiliser une boîte étanche 200 × 120 × 75, façade au logo MRT
- [`app/`](app) : code source de l'appli, construite par `build.sh`
- `publier-site.sh` : met en ligne la page d'installation (`site/`)
- [`tests/`](tests) : simulateur du firmware

## Flasher la carte

ESP32 : Partition Scheme « Huge APP (3MB No OTA/1MB SPIFFS) ». Bibliothèques : ReadyMail, OneWire, DallasTemperature.

Nano : carte « Arduino Nano », fil D0 débranché pendant le téléversement. Bibliothèques : OneWire, DallasTemperature.

## État

Prototype. Les firmwares passent 64 (ESP32), 81 (ESP32 avec modem 4G simulé) et 23 (Nano) contrôles en simulation, mais n'ont pas encore été validés sur une carte réelle, et la liaison Bluetooth comme l'envoi de vrais SMS et le suivi en ligne restent à tester. Les cotes des modules électroniques dans les boîtiers sont estimées.

## Sécurité

Ce montage injecte de l'acide et du chlore. Leur mélange hors du bassin dégage un gaz mortel : bidons, tuyaux et points d'injection séparés. Le contact de débit est obligatoire : il coupe le 12 V des pompes quand l'eau ne circule pas (`schemas/schema5_un_seul_cable.png`), fais raccorder le 230 V par un électricien, et essaie d'abord à l'eau claire. Garde un contrôle manuel régulier de l'eau.
