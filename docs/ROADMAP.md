# Feuille de route

## Ce qui fonctionne

- **Bluetooth LE** : connexion, appairage Nintendo, reconnexion par un simple bouton. La manette
  apparaît à Windows comme si elle était branchée en USB, par une manette USB virtuelle
  ([usbip-win2](https://github.com/vadimgrn/usbip-win2)) : Windows, DirectInput, les jeux SDL et
  Steam la prennent pour la vraie (VID `057E`, PID `2069`).
- **USB** : la manette branchée est utilisée directement. Brancher le câble pendant une session
  Bluetooth fait passer la manette en USB, sans doublon.
- **Entrées** : tous les boutons (dont GL, GR et C), sticks calibrés avec la calibration de la
  manette, gyroscope et accéléromètre, vibrations, batterie, LED du joueur.
- **Audio** : casque et micro branchés sur la manette, en USB comme en Bluetooth. Windows bascule
  tout seul sur le casque de la manette quand on le branche, avec un volume ramené à 70 % au plus.
- **Latence logicielle** : de la notification Bluetooth à la remise du rapport à Windows, 99 % des
  rapports passent en moins de 0,3 ms (mesure affichée dans la page Diagnostic).
- **Application** : une icône dans la zone de notification (batterie, état, menu) et une fenêtre
  en français et en anglais, en thème clair ou sombre (celui de Windows par défaut) : Manette,
  Tester les entrées (avec la traînée des sticks), Audio, Diagnostic, Préférences, À propos.
- **Réglages de la manette** : numéro de joueur affiché par les LED, extinction automatique en
  Bluetooth quand personne ne s'en sert (15 minutes par défaut), pour économiser sa batterie.
- **Appairage depuis la fenêtre**, avec un avertissement quand il remplace celui d'une console (la
  manette ne garde qu'un seul appareil).
- **Liaison rapide** (7,5 ms au lieu de 15 ms, nécessaire au son du casque et au micro en
  Bluetooth) : Windows enregistre la manette comme un appareil appairé, avec la clé de
  l'appairage Nintendo, après l'invite d'élévation et un redémarrage. Pad2Link la met à jour quand
  la manette est appairée de nouveau ; « Désactiver » fait oublier la manette à Windows, aussitôt.
- **Installeur** : pour le compte de l'utilisateur, sans droits administrateur ; usbip-win2
  installé avec le strict nécessaire après l'autorisation de Windows ; démarrage avec Windows. La
  désinstallation retire la liaison rapide et, sur demande, usbip-win2 et les réglages.
- **Mise à jour en ligne** : le daemon regarde une fois par jour les versions publiées sur GitHub,
  vérifie le téléchargement (SHA-256) et met Pad2Link à jour sans invite administrateur, sur
  demande ou automatiquement.

## Ensuite

- **Mode manette Xbox (XInput)**, pour les jeux hors Steam qui ne reconnaissent que les manettes
  Xbox : la manette virtuelle se présenterait en manette Xbox 360, avec le pilote intégré à
  Windows, au choix dans les Préférences (avec l'inversion A/B et X/Y). Sans gyroscope dans ce
  mode.
- **Page « Vibrations »** : l'intensité réglable (utile avec Steam en Bluetooth) et un test des
  vibrations intégrées à la manette.
- **Page « Calibration »** : les calibrations d'usine et de l'utilisateur, et la dérive du
  gyroscope compensée par logiciel, sans rien écrire dans la manette.
- **Paquet winget** : `winget install Pad2Link`, depuis le gestionnaire de paquets de Windows (il
  faudra une installation silencieuse dans l'installeur).

## Plus tard

- **Plusieurs manettes en même temps**, pour le multijoueur local : l'architecture le prévoit.
- Lecteur NFC (amiibo).
- Joy-Con 2 et manette GameCube Nintendo Switch Online.
- Linux et macOS ; un dongle (ESP32, nRF52840) qui réutiliserait la bibliothèque de protocole.

## Écarté

- **Un pilote USB virtuel propre au projet**, à la place d'usbip-win2. Windows ne charge un pilote
  noyau que s'il est signé par Microsoft, ce qui demande un certificat EV payant, et Pad2Link est
  entièrement gratuit. La seule voie gratuite connue, OSSign, qui faisait signer les pilotes de
  certains projets libres, a suspendu ses candidatures. usbip-win2, un logiciel libre déjà signé
  par Microsoft, reste la base ; le mode manette Xbox passera aussi par lui.
- **Signer l'installeur et les exécutables.** Un certificat de signature est payant, et la voie
  gratuite pour les projets libres (SignPath Foundation) demande des démarches trop lourdes pour le
  projet. Windows SmartScreen peut donc avertir au lancement de l'installeur : « Informations
  complémentaires », puis « Exécuter quand même ».

## Limites connues

- Windows n'affiche pas la batterie de la manette dans ses paramètres Bluetooth : la manette
  n'expose pas le service batterie standard. Pad2Link l'affiche dans son icône.
- L'intervalle Bluetooth ne descend pas sous 7,5 ms sous Windows (la console utilise 5 ms).
- En retirant le câble, la manette s'éteint : un appui sur un bouton la reconnecte en Bluetooth.
- Pad2Link n'envoie jamais de commande de mise à jour du firmware, d'écriture en flash ni de
  modification de l'appairage autre que l'appairage Nintendo demandé par l'utilisateur.
