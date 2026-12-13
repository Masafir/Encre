<div align="center">

<img src="assets/encre.png" alt="Icône d'Encre" width="128" />

# Encre

**Remplir un PDF, vite et bien.**

Un petit logiciel natif pour Windows pour compléter un contrat, un formulaire ou un rapport en PDF. Vous pouvez écrire n'importe où, cocher les cases, signer et parapher, puis enregistrer. Tout se fait hors ligne.

![Version](https://img.shields.io/badge/version-1.0.0-648cff)
![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4)
![C++](https://img.shields.io/badge/C%2B%2B-20-00599C)
![Licence](https://img.shields.io/badge/licence-MIT-38a169)

<br />

[![Télécharger Encre pour Windows](https://img.shields.io/badge/T%C3%A9l%C3%A9charger-Encre%201.0.0%20pour%20Windows-2D68DC?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/Masafir/Encre/releases/download/v1.0.0/Encre-1.0.0-Setup.exe)

<sub>Installateur, 2,4 Mo · [Version portable (zip)](https://github.com/Masafir/Encre/releases/download/v1.0.0/Encre-1.0.0-x64.zip) · [Toutes les versions](https://github.com/Masafir/Encre/releases)</sub>

</div>

---

## Pourquoi Encre ?

Les éditeurs PDF classiques savent dessiner et annoter. Remplir un document reste pourtant laborieux : on place chaque zone de texte à la main, on recommence à chaque case à cocher et on remonte sans cesse pour copier ou supprimer. Les services en ligne font mieux, mais votre contrat part alors sur un serveur.

Encre est fait pour **compléter** un document :

- **Le texte s'écrit là où vous double-cliquez**, en WYSIWYG : police, taille, gras, italique, souligné, couleur, alignement, interligne et fond.
- **Les cases se cochent d'un double-clic.** Encre détecte la case sous la souris et y ajuste la croix. Un nouveau double-clic la retire.
- **Un clic sélectionne, un double-clic pose ou modifie.** Un simple clic sur un objet le sélectionne pour le déplacer ou le redimensionner, quel que soit l'outil. Le double-clic pose un nouvel objet, ou ouvre l'édition d'un texte. Glisser avec un outil crée un objet à la taille voulue.
- **Le texte se pose sur les lignes.** Double-cliquez au-dessus d'une ligne pointillée : le texte s'aligne dessus. Double-cliquez dans un cadre : il s'y centre et sa taille s'adapte.
- **Les formulaires PDF sont reconnus.** Le bouton « Préparer les champs » crée une zone par champ. On remplit ensuite avec `Tab`, comme sur un site web. Les cases « peigne » (code postal, IBAN…) sont espacées automatiquement.
- **Tous les ajouts sont listés dans une colonne.** Un clic y mène, et chaque ligne a ses boutons dupliquer et supprimer. Vous n'avez plus à remonter tout le document.
- **Les signatures et les paraphes** peuvent être dessinés, écrits dans une police manuscrite ou importés depuis une image. Pour une image, le fond blanc est supprimé automatiquement. Encre les mémorise. Un paraphe se copie sur toutes les pages en un clic.

Le fichier d'origine n'est **jamais modifié**. Encre enregistre une copie et y ajoute vos éléments par une mise à jour incrémentale : le texte d'origine reste du texte, net et sélectionnable. Le texte ajouté est vectorisé, donc identique à l'écran sur n'importe quel ordinateur. Il reste aussi sélectionnable et indexable grâce à un calque invisible. Si vous rouvrez dans Encre un PDF qu'il a rempli, **tous vos ajouts sont de nouveau modifiables**.

C++20, Win32, Direct2D et DirectWrite. Le rendu des pages passe par le moteur PDF intégré à Windows. Encre ne dépend d'aucun runtime .NET, Electron ou navigateur, et ne se connecte à aucun service en ligne.

## Installer

Téléchargez **`Encre-1.0.0-Setup.exe`** depuis la page [Releases](https://github.com/Masafir/Encre/releases) et lancez-le. L'installation se fait dans votre compte Windows, sans droits administrateur. Elle ajoute Encre au menu Démarrer et propose **« Remplir avec Encre »** au clic droit sur un PDF, ainsi que dans « Ouvrir avec ». Votre lecteur PDF par défaut n'est pas modifié. On désinstalle Encre depuis Paramètres > Applications.

Vous préférez une version portable ? Prenez `Encre-1.0.0-x64.zip`, décompressez-le et lancez `Encre.exe`.

## Outils

| Touche | Outil |
| :--- | :--- |
| `V` | Sélection : déplacer, redimensionner, sélectionner au lasso |
| `T` | Texte (avec l'outil Sélection, un double-clic dans le vide écrit aussi) |
| `D` | Date du jour |
| `X` `C` `O` `Q` | Croix, coche, rond plein, carré plein (et carré, cercle, tiret dans la barre de propriétés) |
| `S` | Signature |
| `P` | Paraphe |
| `F` | Dessin à main levée |
| `H` | Surligner |
| `B` | Masquer, comme au correcteur blanc |
| `R` `E` `L` | Encadrer, entourer, ligne (pour barrer une mention inutile) |
| `I` | Image ou tampon (aussi par glisser-déposer ou `Ctrl+V`) |

## Raccourcis

| Raccourci | Action |
| :--- | :--- |
| Clic / double-clic | Sélectionner (déplacer, redimensionner) / poser un objet ou modifier un texte |
| `Tab` / `Maj+Tab` | Champ de texte suivant / précédent |
| `Entrée` | Modifier le texte sélectionné (`Échap` pour terminer) |
| `Ctrl+D` | Dupliquer |
| `Alt` + glisser | Dupliquer en déplaçant |
| `Ctrl+C` / `Ctrl+V` | Copier, coller (aussi d'une page à l'autre) |
| `Suppr` | Supprimer |
| Flèches | Déplacer de 1 pt (`Maj` : 10 pt) |
| `+` / `-` | Agrandir ou réduire la sélection |
| `Ctrl+Z` / `Ctrl+Y` | Annuler, rétablir |
| `Ctrl+S` / `Ctrl+Maj+S` | Enregistrer, enregistrer sous |
| `Ctrl` + molette, `Ctrl+0` | Zoom, ajuster à la largeur |
| `Espace` + glisser | Se déplacer dans la page |
| `Alt` (en plaçant) | Ignorer l'aimant |
| `F1` | Aide |
| `F4` | Afficher ou masquer la liste des éléments |

## Compiler

Prérequis : Visual Studio Build Tools 2022 ou plus récent, avec le composant C++ Desktop, CMake et le Windows SDK.

```powershell
.\build.ps1
```

L'exécutable est produit dans `dist\Encre.exe`, avec le runtime MSVC lié statiquement (`/MT`). Pour produire l'installateur et l'archive portable dans `dist\`, lancez `.\packaging\build-release.ps1`. Il faut [Inno Setup 6](https://jrsoftware.org/isinfo.php). L'icône se régénère avec `python tools\make_icon.py` (Pillow requis). Les réglages et les signatures mémorisées sont stockés dans `%APPDATA%\Encre\`.

Deux outils de test en console sont compilés avec `cmake --build build --config Release` :

- `pdf_probe <dossier>` analyse la structure de tous les PDF d'un dossier ;
- `export_test <in.pdf> <out.pdf> <out.png>` ajoute des éléments, exporte, relit le résultat et rend la page 1.

| Modification | Fichier |
| :--- | :--- |
| Lecture du PDF (objets, tables xref, flux d'objets, réparation) | `src/core/pdf.cpp` |
| Écriture : mise à jour incrémentale, mode image, champs de formulaire | `src/core/export.cpp` |
| Mise en page du texte, contours des glyphes | `src/core/text.cpp` |
| Éléments, formes des marques, annuler/rétablir, sérialisation | `src/core/model.cpp` |
| Rendu des pages (Windows.Data.Pdf, fil dédié) | `src/core/pdfview.cpp` |
| Pages, éléments, détection des cases et des lignes | `src/ui/canvas.cpp` |
| Barres, panneau, menus, aide | `src/ui/chrome.cpp` |
| Placement intelligent, presse-papiers, styles, fichiers | `src/ui/actions.cpp` |
| Signature et paraphe | `src/ui/signature.cpp` |
| Messages, souris, clavier | `src/ui/window.cpp` |

## Limites actuelles

- **PDF chiffrés** (protégés par un mot de passe propriétaire) : Encre ne peut pas modifier leur contenu. Il les enregistre donc en version image (environ 200 dpi). Le résultat est fidèle, mais le texte d'origine n'est plus sélectionnable.
- **Champs de formulaire** : Encre écrit par-dessus les champs, sans remplir leur valeur interne. Le document imprimé est correct, mais un logiciel qui lit les valeurs des champs les trouvera vides.
- **Pas de signature électronique certifiée** : la signature est une image ou un tracé, comme une signature manuscrite scannée.
- **Saisie IME** (chinois, japonais…) non prise en charge dans les zones de texte.
- L'exécutable n'est **pas signé** : Windows SmartScreen peut afficher un avertissement.

## Licence

MIT.
