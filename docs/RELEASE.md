# Publier une version

## Tester une version compilée par GitHub

Chaque push sur GitHub compile Pad2Link avec MSVC, lance les tests et garde l'installeur deux
semaines : onglet **Actions**, le run du commit, en bas **Artifacts**, `pad2link-setup-<commit>`
(un `.zip` qui contient `pad2link-setup.exe`). Pratique pour essayer une version avant de la
publier, sans compiler sur son PC.

## Publier une version

1. **Partir d'une CI au vert** : dans **Actions**, le run **CI** du dernier commit poussé sur
   `main` doit avoir réussi (Linux et Windows). La compilation croisée sur le PC (clang-cl) ne
   voit pas tous les avertissements de MSVC, qui les traite en erreurs.
2. **Écrire les notes** dans [CHANGELOG.md](../CHANGELOG.md) : une section `## X.Y.Z (date)` en
   tête, en français puis en anglais. Du texte simple et des listes avec « - » : la section
   devient les notes de la release et s'affiche telle quelle dans la fenêtre de mise à jour.
3. **Préparer la version** : `tools/release.sh X.Y.Z`. Le script vérifie que la branche est
   `main`, qu'il ne reste rien à commiter sauf `CHANGELOG.md`, que la section existe et que la
   version est plus récente. Il écrit la version dans `CMakeLists.txt`, `vcpkg.json` et le daemon,
   crée le commit `build: version X.Y.Z` (avec `CHANGELOG.md`) et le tag `vX.Y.Z`, signés si git
   signe les commits. Rien ne part encore du PC.
4. **Envoyer** : `git push origin main vX.Y.Z`.
5. **GitHub prépare la release** (workflow **Release**, environ un quart d'heure) : compilation MSVC
   et tests, vérification que le tag correspond à la version du code, puis un **brouillon** de
   release « Pad2Link X.Y.Z » avec `Pad2Link-X.Y.Z-setup.exe` et les notes, suivies du SHA-256 de
   l'installeur.
6. **Publier** : dans **Releases**, relire le brouillon (corriger les notes si besoin), puis
   **Publish release**. C'est la publication qui propose la version aux utilisateurs : la mise à
   jour en ligne la trouve au démarrage de Pad2Link, une fois par jour, ou depuis la page
   « À propos ».

Le nom de l'installeur doit finir par `-setup.exe` : c'est ce que cherche la mise à jour en ligne,
qui vérifie aussi son empreinte SHA-256 (calculée par GitHub pour chaque fichier joint).

## Si la release échoue

- **Panne passagère** (téléchargement, runner) : dans **Actions**, ouvrir le run et
  **Re-run jobs**. Le brouillon existant reçoit le nouvel installeur et les notes.
- **Erreur dans le code ou les notes, version pas encore publiée** : on garde le numéro. Corriger
  sur `main` (commit normal), puis déplacer le tag sur la correction :
  `git tag -d vX.Y.Z && git tag -s vX.Y.Z -m "Pad2Link X.Y.Z"`, et envoyer avec
  `git push origin main`, `git push origin :refs/tags/vX.Y.Z` puis `git push origin vX.Y.Z`. Un
  brouillon déjà créé reçoit le nouvel installeur et les notes.
- **Erreur découverte après la publication** : corriger sur `main` et publier la version suivante
  (`X.Y.Z+1`) : des utilisateurs ont peut-être déjà installé la version publiée.
- Ne jamais réécrire `main` : la branche est protégée sur GitHub (ni suppression ni force-push).
