#!/bin/bash
# Construit l'APK avec les paquets Ubuntu : aapt apksigner zipalign libandroid-23-java dalvik-exchange, JDK
set -e; cd "$(dirname "$0")/app"; export JAVA_TOOL_OPTIONS= _JAVA_OPTIONS=
# La clé de signature n'est pas dans le dépôt : place mysmartpool.keystore à la racine, sinon une clé de test est créée
[ -f ../mysmartpool.keystore ] || keytool -genkeypair -keystore ../mysmartpool.keystore -storepass "${MSP_PASS:?definir MSP_PASS}" -keypass "$MSP_PASS" -alias msp -keyalg RSA -keysize 2048 -validity 12000 -dname "CN=MySmartPool test"
J=/usr/lib/android-sdk/platforms/android-23/android.jar; O=build; rm -rf $O; mkdir -p $O/cls
aapt package -f -M AndroidManifest.xml -S res -A assets -I $J -F $O/u.apk
# usesPermissionFlags (Android 12) est inconnu de la plateforme 23 : on remplace l'identifiant de l'attribut
python3 - "$O/u.apk" <<'P'
import sys,zipfile,struct
p=sys.argv[1];zi=zipfile.ZipFile(p);items=[(i,zi.read(i)) for i in zi.infolist()];zi.close()
z=zipfile.ZipFile(p,'w')
for i,d in items:
    if i.filename=='AndroidManifest.xml':
        a,b=struct.pack('<I',0x0101001c),struct.pack('<I',0x01010644); assert d.count(a)==1; d=d.replace(a,b)
    z.writestr(i,d)
P
javac -nowarn -source 8 -target 8 -bootclasspath $J -d $O/cls $(find src -name '*.java') 2>&1 | grep -v "^Note\|^warning\|^[0-9]* warning" || true
dalvik-exchange --dex --min-sdk-version=24 --output=$O/classes.dex $O/cls
(cd $O && zip -q u.apk classes.dex); zipalign -f -p 4 $O/u.apk $O/a.apk
apksigner sign --ks ../mysmartpool.keystore --ks-pass env:MSP_PASS --min-sdk-version 24 --out ../MySmartPool-3.6.apk $O/a.apk
apksigner verify --verbose ../MySmartPool-3.6.apk | head -4; rm -f ../*.idsig; rm -rf $O
