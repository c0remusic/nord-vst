# La faceplate évaluée porte 48 013 faces sliver, dont 12 224 à aire nulle

Type: observation
Status: open
Opened: 2026-08-19

## Mesuré

Lecture seule sur la scène connectée (maillage évalué, modificateurs compris),
seuils en m², échelle objet 1 :

    total_faces        100 170
    aire exactement 0   12 224
    < 1e-14             30 344
    < 1e-10             48 013     (= 0,0001 mm²)
    médiane             1,48e-6    (≈ 1,5 mm² — saine)

`band_PIANO` montre le même motif : 11 610 faces sous 1e-14.

## Lecture

Près de la moitié des faces de la tôle sont dégénérées ou sliver — signature
attendue des booléens qui percent ~170 ouvertures. **Sans effet connu sur le
rendu** (une face d'aire nulle ne shade pas), donc aucun instrument actuel ne le
voit et rien ne dit que ça coûte quoi que ce soit aujourd'hui.

Ça compte le jour où cette géométrie sort du rendu : export (FBX/GLTF), boolean
supplémentaire sur la tôle, ou bake — les slivers sont la cause classique des
échecs de boolean et des artefacts d'ombrage en arête de découpe.

## Si ça doit se fermer un jour

Un `Weld` (distance ~1 µm) ou un `dissolve_degenerate` en fin de pile de
modificateurs de la tôle, puis re-mesurer. La sonde est
`mesh_sanity()` dans `blender-mcp/scripts/knob.py` (skill côté `~/.claude`) —
lecture seule, validée sur cette scène le 2026-08-19.
