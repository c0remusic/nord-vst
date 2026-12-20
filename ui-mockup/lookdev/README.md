# Look-dev Blender — et pourquoi il ne se branche pas directement

Session du 2026-08-15. Scène Blender 5.2 et rendus produits en cherchant à faire
ressembler des contrôles à du vrai matériel Nord, mesurés contre les photos
d'Antoine et contre les assets d'un Jun-6 V installé.

## Lis ceci avant de t'en servir

**Cette piste produit des sprites pré-rendus. `ui-mockup/Source/UI/` dessine les
contrôles procéduralement en C++.** Les deux approches ne se composent pas : un
filmstrip se blitte, un `ElectroLookAndFeel` peint. Ce dossier n'est donc pas une
étape du mockup courant — c'est une exploration parallèle, conservée pour ce
qu'elle a **mesuré**, pas pour ce qu'elle livre.

Ce qui transfère vers le C++ : la géométrie et les valeurs. Ce qui ne transfère
pas : le pipeline d'assets.

## Contenu

| Chemin | Quoi |
|---|---|
| `knob-lookdev.blend` | Scène source, HDRI empaqueté, aucune dépendance externe |
| `knob-black-fluted_270deg_99f_256px.png` | Filmstrip 99 frames, alpha, frame 0 = minimum |
| `frames/` | Les 99 rendus individuels, régénérables depuis le `.blend` en ~70 s |
| `ref/` | Frames extraites d'un `.astr` Arturia Jun-6 V — étalon de format |
| `evidence/` | Planches de comparaison : ce sont elles qui justifient les nombres ci-dessous |

## Ce qui a été mesuré

Ces valeurs viennent de rendus comparés côte à côte, pas d'un raisonnement.

- **Filmstrip** : 99 frames, 270°, seed Cycles fixe. Un potard Arturia expédié
  fait 99 frames en 45 px au 100 %. RAM décodée = `w × h × 4 × n` — 24,8 Mo pour
  256 px, quelle que soit la compression PNG.
- **Émission LED** : dépend de la **surface** de l'émetteur, pas transposable.
  Lentille ronde de 3 mm → 1,5. Réglette de 9 segments → 0,6. Au-delà, la teinte
  part au blanc. Sous view transform **Standard** ; AgX compresse et survit plus
  haut.
- **Grain** : cellules Voronoi ~0,08 mm dans le bump, bruit ~0,2 mm dans la
  rugosité. En dessous ça lit propre, au-dessus ça lit paillettes. L'échelle des
  textures procédurales est en **unités de coordonnées** — à l'échelle matériel,
  les valeurs des tutoriels sont ~70× trop grossières.
- **Bouton** : base en rectangle arrondi, liseré ~0,9 mm, pavé central surélevé
  de 0,55 mm portant un creux de ~0,25 mm. Rayon de coin 1,3 mm sur la base.
- **Réglette** : les segments sont **plats et à fleur** derrière un masque
  sérigraphié **noir** ; c'est le noir qui les détache. Les allumés débordent
  visiblement sur le masque — sans ce débord, ça lit imprimé.
- **LED éteinte** : gris-olive désaturé, jamais noire. Une lentille diffusante
  éteinte diffuse l'ambiante et perd sa teinte.

## Ce qui reste faux

Le bouton porte un artefact d'ombrage sur une extrémité de son pavé, et il est
posé sur le panneau sans corps de contacteur ni encastrement. Le creux court dans
la longueur ; si le doigt se pose en travers, c'est l'autre sens — jamais tranché.

Le rouge du panneau est inventé, pas prélevé sur une photo.

## Méthode, si quelqu'un reprend

Douze géométries de bouton lues sur photo, toutes fausses, cinq avec la courbure
inversée. Ce qui a débloqué : une phrase d'Antoine, un croquis en coupe, une
capture annotée. Jamais une image de plus.

Après deux lectures ratées de la même feature, demander une coupe et des chiffres.
Et construire ces formes en **extrudant un profil**, pas en taillant une boîte au
booléen — deux booléens ont réussi sans rien modifier dans cette session, sans
lever la moindre erreur.
