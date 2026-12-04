# Options de Pad2Link

*[English](OPTIONS.en.md)*

Pad2Link tourne en arrière-plan, avec une icône dans la zone de notification, près de l'horloge.
Un clic gauche sur cette icône ouvre la fenêtre de Pad2Link, un clic droit son menu. Survoler
l'icône affiche la version, l'état de la manette, la batterie, et si le casque ou le micro sont
utilisés.

Les réglages sont enregistrés dans `%APPDATA%\Pad2Link\settings.toml`.

## Langue

*Par défaut : la langue de Windows.*

Français ou anglais, pour la fenêtre de Pad2Link et le menu de son icône. Le choix s'applique
aussitôt, sans redémarrer.

## Thème

*Par défaut : le thème de Windows.*

Sombre ou clair, pour la fenêtre de Pad2Link. Avec « Thème de Windows », elle suit le mode choisi
pour les applications (Paramètres > Personnalisation > Couleurs), même s'il change pendant qu'elle
est ouverte. L'installeur suit toujours le thème de Windows.

## Numéro de joueur

*Par défaut : joueur 1.*

Le numéro que les LED de la manette affichent, de 1 à 8. Le changement s'applique aussitôt, en
Bluetooth comme en USB. Quand Steam utilise la manette, il choisit lui-même le numéro selon la
place du joueur dans la partie.

## Extinction automatique

*Par défaut : après 15 minutes.*

En Bluetooth, la manette s'éteint d'elle-même quand personne ne s'en sert pendant la durée choisie
(5, 10, 15 ou 30 minutes, une heure, ou jamais), pour économiser sa batterie. Un appui sur
n'importe quel bouton la rallume et la reconnecte. Compte comme une utilisation : un bouton, un
stick qu'on bouge, ou le casque et le micro de la manette quand Windows s'en sert (musique, appel).
Branchée par câble, elle ne s'éteint pas.

## Son sur la manette quand un casque y est branché

*Activée par défaut.*

Quand tu branches un casque sur la prise jack de la manette, Windows bascule tout seul sur le
casque de la manette, et sur son micro si le casque en a un. Quand tu le débranches, que tu
éteins la manette ou que tu quittes Pad2Link, Windows revient sur tes appareils habituels
(haut-parleurs, carte son…).

- Pad2Link retient tes appareils habituels, même d'une session à l'autre. Si tu changes de
  sortie à la main pendant que la manette est connectée sans casque, il retient ce nouveau
  choix.
- Sans casque branché, Pad2Link empêche Windows de mettre la manette en sortie par défaut : le
  son n'irait nulle part.
- Les trois usages de Windows suivent : sons généraux, multimédia et communications (Discord,
  Teams…).

À désactiver si tu préfères choisir toi-même la sortie dans les paramètres de son de Windows.

## Garder la sortie casque prête (son instantané)

*Activée par défaut.*

Quand rien ne joue, la sortie casque de la manette se met en veille. Quand un son repart, la
manette met environ une demi-seconde à rouvrir la prise jack, et le début du son est perdu. On
le remarque surtout sur les sons courts : notification, bruitage…

Avec cette option, tant qu'un casque est branché, Pad2Link garde la sortie de la manette active
en lui envoyant du silence. Les sons partent alors immédiatement, sans début coupé.

- Contrepartie : la radio de la manette reste occupée tant que le casque est branché, ce qui
  consomme un peu plus de batterie. Sans casque, l'option ne fait rien.
- En Bluetooth, les rapports de la manette arrivent alors souvent par paires : la gigue affichée
  passe d'environ 3 ms à 7 ms (page Diagnostic), sans effet sensible en jeu.
- À désactiver pour économiser la batterie si les débuts de sons coupés ne te gênent pas.

## Démarrer avec Windows

*Activé par défaut à l'installation (case de l'installeur).*

Pad2Link se lance à l'ouverture de ta session Windows. La manette est alors prête dès que tu
appuies sur un bouton. Pas besoin de droits administrateur : le réglage est propre à ton compte.

## Rechercher les mises à jour

*Activé par défaut.*

Pad2Link regarde au démarrage, puis une fois par jour, si une nouvelle version est publiée sur
GitHub : une simple requête, sans rien envoyer sur toi. Désactivé, il ne regarde que quand tu le
demandes (« Rechercher une mise à jour », page « À propos »).

## Installer les mises à jour automatiquement

*Désactivé par défaut. Demande la recherche des mises à jour.*

Désactivé, une nouvelle version trouvée est annoncée par une notification, et la fenêtre propose
**Mettre à jour** ou **Plus tard**. Activé, Pad2Link l'installe seul : il vérifie le
téléchargement (SHA-256), se ferme, se met à jour et redémarre en quelques secondes, sans invite
administrateur. La même case figure dans la fenêtre de mise à jour.

## Ouvrir le dossier des journaux

Ouvre le dossier où Pad2Link note ce qu'il fait (`%LOCALAPPDATA%\Pad2Link\logs`) : connexions,
batterie faible, bascules audio, erreurs. C'est utile pour signaler un problème. Aucune donnée
n'est envoyée.

## Appairage et liaison rapide (page Manette)

**Appairer avec ce PC** enregistre ce PC dans la manette : ensuite, un appui sur n'importe quel
bouton la reconnecte. Clique, puis appuie sur le bouton SYNC, sur le dessus de la manette. La
manette ne garde qu'un appareil : une console avec laquelle elle était appairée devra l'appairer
de nouveau.

**La liaison rapide** fait passer la manette à 7,5 ms au lieu de 15 ms : le son du casque et le micro
en Bluetooth en ont besoin. Windows enregistre la manette comme un appareil appairé, avec la clé de
l'appairage : il faut accepter l'invite de Windows (droits administrateur), puis redémarrer une
fois. Si tu appaires de nouveau la manette, Pad2Link propose de mettre la liaison rapide à jour
(sinon la manette risque de ne plus se connecter). « Désactiver » fait oublier la manette à Windows
(comme « Supprimer l'appareil » dans ses Paramètres) et retire ces réglages, sans redémarrer.

## À savoir

- **Batterie** : Windows ne peut pas afficher la batterie de cette manette dans ses paramètres
  Bluetooth, car elle n'expose pas le service batterie standard. Pad2Link l'affiche dans son
  icône (pourcentage approximatif, charge en cours) et prévient vers 15 %.
- **Reconnexion** : quand la manette s'éteint ou s'éloigne, Pad2Link s'en aperçoit en une
  seconde et l'attend. Un appui sur un bouton suffit pour la reconnecter.
- **Volume du casque** : à chaque branchement d'un casque sur la manette, Pad2Link ramène son
  volume à 70 % s'il était plus haut, pour épargner tes oreilles (en USB comme en Bluetooth). Un
  volume plus bas reste tel quel, et tu peux le remonter ensuite.
- **Câble USB** : brancher le câble fait passer la manette en USB au bout de quelques secondes (la manette virtuelle disparaît, le son passe par le câble). En retirant le câble, la manette s'éteint : appuie sur un bouton pour la reconnecter en Bluetooth.
