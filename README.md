# MySmartPool 3

Régulation de piscine à monter soi-même : une carte ESP32 (ou un Arduino Nano avec un module HM-10) mesure le pH, le Redox et la température, pilote trois pompes doseuses et parle à une appli Android en Bluetooth.

## [Installer l'appli Android](https://maxmonneret.github.io/MySmartPool/)

Android 7 ou plus récent. Ouvre le lien sur le téléphone, autorise l'installation, puis **Connecter la carte > Essayer la démo** pour découvrir l'appli sans matériel.

<p><img src="docs/ecran-bassin.png" width="230" alt="Écran Accueil"> <img src="docs/ecran-historique.png" width="230" alt="Écran Historique"> <img src="docs/ecran-parametres.png" width="230" alt="Écran Paramètres"></p>

## Contenu

- [`docs/Dossier_MySmartPool.pdf`](docs/Dossier_MySmartPool.pdf) : guide complet, à lire en premier
- [`firmware/MySmartPool_v3`](firmware/MySmartPool_v3) : code pour ESP32 DevKit ou Arduino Nano ESP32
- [`firmware/MySmartPool_Nano`](firmware/MySmartPool_Nano) : code pour Arduino Nano classique + HM-10 ([câblage](schemas/schema_nano_hm10.png))
- [`schemas/`](schemas) : câblage de la carte, des pompes et du bassin
- [`boitiers-3d/`](boitiers-3d) : boîtiers à imprimer (STL et STEP)
- [`app/`](app) : code source de l'appli, construite par `build.sh`
- `publier-site.sh` : met en ligne la page d'installation (`site/`)
- [`tests/`](tests) : simulateur du firmware

## Flasher la carte

ESP32 : Partition Scheme « Huge APP (3MB No OTA/1MB SPIFFS) ». Bibliothèques : ReadyMail, OneWire, DallasTemperature.

Nano : carte « Arduino Nano », fil D0 débranché pendant le téléversement. Bibliothèques : OneWire, DallasTemperature.

## État

Prototype. Les firmwares passent 37 (ESP32) et 23 (Nano) contrôles en simulation, mais n'ont pas encore été validés sur une carte réelle, et la liaison Bluetooth reste à tester. Les cotes des modules électroniques dans les boîtiers sont estimées.

## Sécurité

Ce montage injecte de l'acide et du chlore. Leur mélange hors du bassin dégage un gaz mortel : bidons, tuyaux et points d'injection séparés. Alimente les pompes en 12 V depuis une sortie asservie à la filtration, fais raccorder le 230 V par un électricien, et essaie d'abord à l'eau claire. Garde un contrôle manuel régulier de l'eau.
