# remember — nord-vst

Debug insights, environment quirks and traps. Not permanent rules — those live
in `CLAUDE.md`. Not decisions — those are wayfinder tickets under `.scratch/`.

## Environment

**An installed VST3 is silent without `content` above it.** The plugin finds
its content by walking up from its own binary (`contentDirectory()`), so a copy
installed under `%LOCALAPPDATA%\Programs\Common\VST3` loads, shows its panel and
plays nothing. The install is the build's `Nord VST.vst3` copied there plus a
junction `...\Common\VST3\content` to the repository's `content`. Check:
`nordvst_plugin_scan --render "<installed .vst3>"` prints the peak of C4 held
1 s (0.16 with the junction, 0 without; 2026-12-09).

**PDF rendering: `pdftoppm` is not installed.** The `Read` tool's PDF page
rendering fails with a poppler-utils error. `py -3.13 -m pip install pymupdf`
works and does more: `page.get_pixmap(dpi=N, clip=Rect)` renders any region at
any resolution, `page.get_images(full=True)` lists embedded rasters with their
true pixel dimensions, and `page.get_drawings()` exposes vector paths with
bounding boxes. That last one is how the Nord panel artwork was located and
measured — the panel is vector, so there is no resolution ceiling.

**The Windows console is cp1252.** Printing non-ASCII from Python raises
`UnicodeEncodeError: 'charmap' codec can't encode character`. Bites when dumping
decoded binary tags or PDF text. Sanitise before printing:

```python
def ascii_only(s):
    return ''.join(c if 32 <= ord(c) < 127 else ' ' for c in s)
```

**Full-disk search: use `find`, not `Get-ChildItem`.**
`Get-ChildItem -Path C:\ -Recurse -Include *.ext` dies on access-denied
directories and returns nothing while still exiting 1, so a failed scan is
indistinguishable from an empty result. `find /c /d -iname "*.ext" 2>/dev/null`
swallows the permission errors and completes. Note **both drives** — this
machine has `C:` and `D:`, and a C-only scan missed nothing but proved nothing
either.

## The Live bridge (`C:\dev\tuple\tools\live-mcp\`)

**Path is ONE quoted argument, not space-separated argv.** This is the trap that
costs a round trip:

```bash
node tools/live-mcp/probe.mjs get "live_set tracks 0" devices    # right
node tools/live-mcp/probe.mjs get live_set tracks 0 devices      # silently wrong
```

The second form does not error — it returns the *track list* every time,
because only the first two arguments are read as `(path, prop)`. Four different
tracks appearing to hold identical devices is the tell.

**Check what set is open before assuming it is disposable.** `ping` returns
`set_name: ""` even when a real project is loaded. Read `live_set` `tracks`
first: a set with named tracks is the user's working project, and the bridge has
no undo, so nothing may be written to it.

Reads that need no write, and answer a lot:
`get "live_set tracks N devices M" parameters` gives the plugin's **published**
parameter list — the thing that decides whether a host can reach anything.

## Nord formats

**Read across the corpus, never from one file.** Two traps caught this way:

- In the `.nsmp` `map` section, `header[5]` reads 15 on a 15-stroke file and
  *also* 15 on a 21-stroke file. The zone count is `header[31]`. One file would
  have enshrined the wrong byte.
- In `.npno`, the 6.x generation puts `CNSP` at 0x2C and the 5.x generation does
  not. A single-generation sample would have produced a decoder that fails
  silently on half the library.

**`stk` region pointers are compressed-stream words, not samples**, whatever
OpenNord's `readStrokeLoop` calls them. `end - start` is the stroke's compressed
length ÷ 4, which makes the audio start computable rather than searchable — and
that is what recovered the stroke previously recorded as undecodable.

**A failing test questions the reading before the test** (corrected 2026-12-16).
A splice test rejected the loop `[+0x1b, +0x24]` twice, and it was right: the loop
is `[+0x24, end]`, stored already faded, its frames equal at both ends on every
stroke. The test was blamed instead, for a crossfade the format does not leave to
the player, and a weaker one (stationarity) was found that the wrong region passed.
It was never run on another pair of pointers. Four months of held notes came back up
at each wrap. `docs/references.md`, *The loop points*.

## References

**L'artwork sert la mise en page, jamais la forme.** Le rayon de coin du bloc a
eu trois sources et trois réponses : le dessin vectoriel du manuel le rendait
quasi carré, une note héritée d'un cap de 11,2 mm disait 1,40, et les
photographies disent 0,80 — douze coins sur six caps, ajustés en sous-pixel,
quartiles sur le même pas. Ce que le dessin sait mieux que quiconque, ce sont
les *positions* : c'est ce que `source/plugin/PanelLayout.h` en tire.

**Ratisser les références : le serveur d'assets Nord répond, les revendeurs
non.** Chaque page produit de `nordkeyboards.com` porte une vue de section par
modèle sous `media/original_images/` ou `media/images/`, et les pièces sont
partagées entre modèles — un gros plan de Wave 2 mesure un cap d'Electro. 39
photos rassemblées ainsi. Sweetwater répond 403 à un fetch, Thomann 404.

**An illustration is not a reference.** Clavia's vector artwork and a plugin
skin were both measured carefully and both lie about the hardware: they shade
with linear gradients and uniform strokes, which no lit surface does. The tell
was already in the code — matching the drawing's cap gradient needed a dish
deeper than the housing was tall. A drawing has no physical constraint; when a
model has to break one to match a reference, the reference is the drawing.

Real photographs live in `content/reference/`, which is inside the ignored
`content/` tree like the rest of the Nord material — they are re-fetchable
rather than committed:

```
https://assets.nordkeyboards.com/nord-assets-prod/media/original_images/
    NE6D-Organ-Section_1.jpg          flat on, both button mouldings
    Electro6_synth-section.jpg        angled, knobs and selectors
    Electro6_piano-section-angle.jpg
    NE6-Dual-Organ-Mode_2.jpg
    Electro6_img3.jpg                 whole instrument
```

Those URLs come off the product's **overview** page, which WebFetch can read.
The images-and-videos page is a JS shell and gives up nothing.

`NE6D-Organ-Section_1.jpg` is the one worth keeping: flat on, both button
mouldings in one frame, parts at 64 × 32 px so a column lines up with a column
taken from a control drawn at the same size.

**The manual holds no product photograph.** Ten rasters, of which the two large
ones are screenshots of Nord's own software and the rest are certification
marks; the only real photos are two cover thumbnails where a button is 6 × 3 px.

**Nord's press photos are on the same host, under `media/images/`**, and the
Electro 7 ones are flat, clean and big enough to trace a button out of:

```
https://assets.nordkeyboards.com/nord-assets-prod/media/images/
    chdvhm86/NE7%2073%20-%20piano-crop-left%20-%20260429.width-800.jpg
    564BzI8O/NE7%2073%20-%20effects-top-crop%20-%20260429.jpg.width-800.jpg
    45uiE0kc/NS4-Panel-synth.width-800.jpg        portrait caps live here
    L0rPACoR/NS4-Panel-effects.width-800.jpg
```

The `.width-800` renditions are what the page references; stripping the suffix
to ask for an original returns something that is not an image.

**Tracing a dithered bitmap: two traps.** Band colours must come from the band
itself, not from the cumulative mask the band is painted with — the masks stack
so adjacent fills cannot seam, but averaging a stacked mask mixes every lighter
tone into every darker one and drags the hue off anything coloured. And
de-dither with a median, not a blur: the blur removes the alternation and the
bevel with it, and pulls the background into the outer line.

## JUCE

**`drawImage` is multiplied by the context's current fill opacity.** Whatever
the last `setColour` left in the graphics state applies to the blit, so a panel
routine that signs off with `setColour (something.withAlpha (0.8f))` makes every
control drawn after it 80 % transparent. Over a light panel that lifts the dark
parts of a control by a fifth of the panel's brightness — indistinguishable by
eye from shading that has come out grey, and it survives any amount of tuning of
the shading. `g.setOpacity (1.0f)` before the blit.

**Judge a drawn control on its own, not on the sheet.** The same lift above, and
any alpha the control itself carries, only separates from a shading fault when
the part is written out over nothing. `tools/ui_check_main.cpp` takes a second
path argument for exactly that.

## Tooling

**ralph-loop: the completion promise must be wrapped in tags.** The stop hook
extracts with `perl -0777 -pe 's/.*?<promise>(.*?)<\/promise>.*/$1/s'` and does a
literal string compare against `completion_promise` in
`.claude/ralph-loop.local.md`. Emitting the promise as bare text never matches
and the loop re-fires indefinitely. A loop started without `--max-iterations`
or `--completion-promise` has no stop condition at all; both fields can be
edited into the state file after the fact.

**`compose_panel.py` regenerates the table, not the header.** Running
`py -3.13 tools/compose_panel.py` alone (to get a fast `layout_check` read)
rewrites `panel_openings.json` but leaves `source/plugin/PanelLayout.h` behind —
the header comes from a separate pass, `tools/emit_layout.py`. The
`check_panel_table` hook then blocks the next edit with "PanelLayout.h is stale
against its table". Always run the pair: `py -3.13 tools/compose_panel.py &&
py -3.13 tools/emit_layout.py`. Paid 2026-08-21, when a focus-column commit shipped
the regenerated table without the header and the hook caught it a change later.

## Blender : brancher le MCP plutôt que relancer en headless

Le serveur MCP parle à un Blender **déjà lancé**, sur `localhost:9876` ; sans
lui, chaque tool rend `Cannot connect to Blender at localhost:9876`. L'addon est
une extension, `bl_ext.user_default.mcp`, installée sous
`%APPDATA%\Blender Foundation\Blender\5.2\extensions\user_default\mcp`.

Pour l'ouvrir depuis une session :

```bash
"/c/Program Files/Blender Foundation/Blender 5.2/blender.exe" --python start_mcp.py &
```

avec `start_mcp.py` qui fait, dans cet ordre — l'ordre compte, le serveur refuse
de démarrer sans l'accès réseau :

```python
bpy.context.preferences.system.use_online_access = True
bpy.ops.preferences.addon_enable(module='bl_ext.user_default.mcp')
bpy.context.preferences.addons['bl_ext.user_default.mcp'].preferences.use_autostart = True
bpy.ops.blmcp.server_start()
bpy.ops.wm.save_userpref()
```

Le log confirme par `Info: MCP server started on localhost:9876`. `netstat` ne
montre rien d'utile, ne pas s'y fier.

Deux pièges une fois connecté :

- `execute_blender_code` n'a **pas** `bpy` dans son espace de noms. L'importer.
- Un screenshot de fenêtre attrape le splash et toute l'UI. Passer par
  `bpy.ops.render.opengl(write_still=True, view_context=True)` avec un
  `temp_override(area=…, region=…)` : c'est le viewport seul.
- Cadrer par matrice (`region_3d.view_rotation` / `view_distance`), jamais par
  `view3d.view_orbit` : un orbit est relatif à la vue courante, donc les mêmes
  deux appels cadrent autre chose à chaque fois.

Ce que ça donne que le headless ne donne pas : **voir** la géométrie. Le bouton
vertical qui sortait en disque, et l'étoile au centre du plateau, se lisent d'un
coup d'œil dans un viewport ; déduits de rendus, ils ont coûté chacun deux ou
trois hypothèses fausses. Le script `tools/blender/button.py` reste le build —
les douze assets doivent se régénérer d'une commande, sans dépendre de l'état
d'un Blender ouvert — mais le look-dev se fait dans la session vivante.

## Look-dev : ce que cette session a payé cher

**Mesurer sur beaucoup d'échantillons, jamais un.** Chaque nombre de
`tools/blender/button.py` arrivé d'une lecture unique s'est révélé faux :
le plateau lu sur une ligne de scan (17,0 au lieu de 15,1), le roulement lu sur
une vue à plat (0,85 au lieu de 0,35), le pli du nez lu sur une photo de
composant (1,30 au lieu de 0,45), le grain choisi à l'œil sur un balayage
(0,09 au lieu de 0,030), le rayon de coin hérité d'une autre pièce (1,40 au lieu
de 0,80). Les outils qui font la mesure correctement existent maintenant :
`tools/grain_check.py`, `tools/knob_check.py`, `tools/profile_check.py`.

**Le plancher de bruit se cherche, il ne se désigne pas.** Lu sur ce qui
ressemblait à du verre d'OLED lisse il sortait à 1,28 — au-dessus du grain du
cap — et la conclusion aurait été « les caps n'ont pas de texture ». Cinquième
centile des patches sombres les plus calmes de l'image : 0,09.

**Un trait autour d'une forme n'est pas forcément la forme.** Le trait au pied
de la jupe a survécu à G1, puis G2, puis à un bourrelet élargi, parce que
c'était **la couture du booléen** : un solide unioné pose une boucle d'arêtes
et retriangule les deux surfaces contre elle, tangence ou pas. Correction :
évaluer la forme en champ de hauteur et déplacer les sommets du corps. Le bouton
ne porte plus aucun booléen.

**Une rupture de courbure se lit comme une arête.** Arriver *tangent* ne suffit
pas : un cubique de Hermite atterrit avec une dérivée seconde non nulle, donc la
surface passe de courbe à plate d'un coup. Quintique avec pente *et* courbure
nulles aux deux bouts. Sa limite de monotonie est 2,50 fois la pente moyenne,
trouvée par bissection ; au-delà, douve autour du pavé.

**Voronoi = cuir.** Une texture cellulaire a une taille caractéristique et des
parois visibles. Le vrai grain moulé est un bruit fractal en 1/f, sans pic dans
son spectre radial. La table de la skill `plugin-gui-design` nomme Voronoi pour
« la texture sablée du moule » — faux pour cette pièce.

**Choisir la fréquence contre l'asset, pas contre un beau rendu.** 224 px pour
24 mm = 9,3 px/mm : un grain de moule à 0,05 mm fait 0,47 px, invisible quoi
qu'on fasse. 0,22 mm fait 2 px, c'est le plus fin qui survive.

**L'élévation orthographique tranche ce que le trois-quarts ne peut pas.** Le
deck a été modélisé bombé pendant deux commits sur une lecture de photos
d'angle : de face ou de trois quarts on ne voit que le reflet, et le reflet d'un
creux peu profond et celui d'une bosse peu profonde ont la même forme.

**Blender, pièges attrapés** — `harden_normals` écrit des normales scindées que
les booléens retriangulent (trait en diagonale) ; le pôle d'une UV-sphere
d'INTERSECT devient une étoile au centre de la pièce ; un shadow catcher sans
matériau est un plancher blanc à 0,8 d'albédo qui remplit toutes les pentes ;
un chemin de rendu relatif sous `--factory-startup` ne se résout nulle part et
`wrote …` s'affiche quand même ; empiler un second biseau sur une arête déjà
arrondie biseaute toute la chaîne (mur strié, balayage sans effet).

**Comparer deux résolutions se fait en millimètres, jamais en pixels.** La
première mesure d'ombre comparait le pied de la pénombre d'un côté avec sa queue
lointaine de l'autre : 4 px valent 1,6 mm sur une photo où le cap fait 61 px et
0,4 mm sur un rendu de 224. Les deux instruments qui comparent hardware et rendu
(`profile_check.py`, `shadow_check.py`) posent leur coupure en millimètres et
convertissent par la largeur connue de la pièce.

**Ne pas prendre la référence « au loin » à l'intérieur d'un sprite.** Le
rapport d'ombre sortait *plus sombre* quand le monde s'éclaircissait — à
l'envers — parce qu'il mesurait comment un shadow catcher encode dans l'alpha,
pas l'ombre. La valeur non ombrée est celle de la plaque du panneau, connue
exactement sans être mesurée.

**Un cadre d'asset trop serré coupe la pénombre.** 2 px de plaque sous le bloc :
la queue était tranchée par le bord du sprite et lisait comme une barre sombre
sous la pièce. `ortho_scale` à 1,22 fois la largeur, décalé du côté où l'ombre
tombe.

**« Trop clean » a deux couches, et aucune n'est mesurable sur une photo de
presse** — ce sont des instruments neufs, photographiés pour paraître neufs.
Rayures de manipulation (bruit étiré sur un axe, épars, rugosité seule) et
polissage des arêtes (pointiness en négatif sur les convexités). Gardées
petites volontairement : de quoi casser l'uniformité, pas de quoi raconter une
usure que la référence ne soutient pas.

## Percer une tôle dans Blender : quatre échecs qui rendent tous pareil

Le panneau percé a produit quatre rendus successifs qui **ressemblaient à un
panneau et étaient faux**, chacun trouvé par l'arithmétique et aucun à l'œil.
Le contrôle qui les attrape tient en une ligne : **comparer l'aire de la face du
dessus ET celle du dessous à la liste d'ouvertures**. Trois des quatre passent
un contrôle sur le dessus seul.

- **Blender n'a pas de face à trous.** Un booléen sur une tôle percée rend une
  n-gon « en trou de serrure » : une seule face de 743 sommets dont la frontière
  rentre dans chaque ouverture et ressort par la même couture. Son *aire est
  juste*, donc toute vérification géométrique passe — et rien ne la tessellise :
  Cycles rebouche les ouvertures, le modificateur Triangulate aussi, aux deux
  qualités, et l'aire remonte de 76 792 à 84 459 mm². **Subdiviser la tôle avant
  de percer** : des cellules plus petites qu'une ouverture, aucune couture plus
  longue qu'une cellule. Et la règle vaut à **toute épaisseur** : deux tentatives
  de percer les bandes de 0,4 mm avaient conclu « MANIFOLD déchire une plaque si
  fine » — c'était le cube plein, pas l'épaisseur. Grillagée au même CELL, la
  même plaque prend ses 21 découpes avec les deux faces exactes à 0,16 mm²
  (2026-08-20, prototypé dans le Blender ouvert avant d'écrire `punch_bands`).
- **`switch_body` construit son solide posé sur z = 0, pas centré.** Un outil de
  découpe placé au plan médian ne prend que la moitié haute : cuvette de 0,8 mm
  au lieu d'un trou, et vue de dessus c'est un rectangle de panneau exactement
  de la couleur du panneau. `punched_panel` de `button.py` a le même défaut,
  sans conséquence parce que son panneau est un shadow catcher.
- **`EXACT` lâche sans motif.** Deux ouvertures sur trente-trois coupaient le
  dessus et pas le dessous, sans voisin proche, sans recouvrement, sans face
  coplanaire, et échouaient pareil percées seules — donc ce n'était pas
  l'opérande. **`MANIFOLD`** (Blender 5.2) les passe toutes les trente-trois, à
  l'aire près. `FLOAT` enlève 152 mm² de trop.
- **Un booléen recopie les slots de matériau de l'outil de découpe**, qui n'en a
  aucun : la tôle ressort avec un slot 0 vide, toutes ses faces pointées dessus,
  et le matériau ajouté ensuite atterrit en slot 1 où rien ne regarde. Rendu :
  le gris 0,8 par défaut de Blender, qui est une couleur de panneau plausible.
  Ce qui l'a trahi, c'est d'être parfaitement **neutre** — 167 167 167 — alors
  que la peinture mesurée ne l'est pas.

**Une tolérance s'écrit dans l'unité de la scène.** Le premier contrôle demandait
un accord à `1e-9` m², soit 0,001 mm², et échouait sur une tôle qu'il venait de
mesurer exacte. Le défaut réel vaut une ouverture entière : 322 mm².

## Importer un SVG dans Blender

- **Une courbe 2D refuse un `transform_apply`** ; une courbe 3D **n'est pas
  remplie**. Extrudée en 3D, une lettre est un ruban qui suit son contour — des
  murs, pas de faces — et le panneau rend nu avec l'encre présente, placée et
  invisible. Donc : 3D pour cuire l'échelle, retour en **2D** pour le
  remplissage. L'énumération de `fill_mode` diffère entre les deux modes
  (`FULL/BACK/FRONT/HALF` en 3D, `NONE/BACK/FRONT/BOTH` en 2D), donc l'ordre
  n'est pas cosmétique.
- **L'importeur amène son propre matériau en slot 0**, comme le booléen.
- **L'importeur bascule déjà le y.** La page descend, la scène monte, ça
  ressemble à un miroir — et un miroir retourne les *glyphes*, pas leurs places :
  panneau épelant MONO en WONO, OCTAVE UP imprimé là où va OCTAVE DOWN. Il reste
  une translation.
- **Poser l'import sur un repère explicite, jamais sur sa boîte englobante.** La
  boîte de l'encre n'est pas le panneau : son glyphe le plus à gauche n'est pas
  le bord, et son étendue n'est pas la largeur. Calibrer dessus étire les
  légendes jusqu'à ce que leur étendue égale la plaque et les glisse dans le
  coin — 1,2 mm de décalage, invisible seul, visible en comparant deux variantes
  du même crop. `extract_legends.py` dessine donc un rectangle de repérage sur
  le viewBox, et il se supprime après calage.

## Lire des tracés d'un PDF

**Chaîner les segments en contours.** Un glyphe est une suite fermée de lignes
et de cubiques bout à bout ; écrit avec un `M` par segment, ça donne autant de
sous-chemins ouverts, et le remplissage rend des éclats. La première extraction
a fait exactement ça et **avait l'air de marcher** — chaque légende à sa place,
PROGRAM épelé en une gerbe d'arcs. Blanc sur blanc, il a fallu un fond ardoise
pour seulement le voir.

## Le contrat de coordonnées du panneau

**`x, y` est un centre**, partout : `panel.py` perce une ouverture centrée
dessus et `gen_layout.py` en émet. Écrire un coin haut-gauche décale chaque cap
d'un demi-cap — visible tout de suite dans une maquette, **silencieux dans la
façade**, parce que rien ne regarde un trou.

## Travailler sous les yeux d'Antoine

**Le look-dev se fait dans SA session, pas en headless — et la règle a été
enfreinte le lendemain de son écriture.** Le 2026-08-17 il a redemandé deux
fois, la seconde avec vingt-huit points d'interrogation : « Combien de fois je
dois te dire d'utiliser le mcp ? ». La version d'avant disait « le dire coûte
une phrase », et l'annoncer ne suffit pas : ce qu'il veut, c'est **voir**.
Partage : regarder une géométrie, juger un matériau, cadrer → MCP, dans son
Blender. Regénérer les douze assets d'une commande → headless, parce que le
build ne doit pas dépendre de l'état d'une fenêtre ouverte. Entre les deux, MCP.

**L'espace de travail « Rendering » n'a aucune vue 3D**, et c'est là que le
laisse un rendu. Un `next(a for a in ... if a.type == 'VIEW_3D')` lève
`StopIteration` et ça ressemble à un bug de script. Le MCP a
`jump_to_tab_by_space_type('VIEW_3D', allow_edits=True)`.

**Un `execute_blender_code` de diagnostic qui appelle `clear()` vide sa scène.**
Fait une fois : la vue est revenue noire avec un point au centre, et j'ai
cherché du côté de l'éclairage. Un diagnostic qui reconstruit doit reconstruire
en entier, ou travailler sur une copie.

**`bound_box` est en coordonnées locales.** Comparée à des demi-dimensions en
monde, elle raconte un décalage qui n'existe pas — ça m'a fait conclure à un
placement faux alors qu'il était juste, et chercher au mauvais endroit.

**Le matcap ne montre pas les matériaux.** Il ombre depuis les normales en
espace écran — parfait pour juger une silhouette, incapable de montrer une
texture. Pour faire voir un grain : aperçu matériau, et caméra assez près, sinon
0,22 mm est sous-pixel.

**L'espace de travail « Rendering » n'a aucune vue 3D.** Y laisser Blender après
un rendu donne un écran vide qui ressemble à une scène cassée.

**Après *une* identification ratée, faire pointer.** Le trait autour du pavé a
été corrigé deux fois au mauvais endroit — bourrelet élargi, puis pied de jupe —
parce que je devinais lequel des trois traits candidats il désignait. Une capture
fléchée a tranché en un échange. La skill le dit déjà : changer de source plutôt
que deviner mieux.

**Une plainte de forme qui se répète se convertit en rapport avant tout
réglage.** « C'est pas rectangle » est resté insoluble deux tours ; le calcul
« 1,10 mm de mur droit sur 2,4 hors tôle, donc plus de la moitié de la face est
du pli » l'a rendu traitable immédiatement.

**« Non connecté » est un état, pas un constat.** Le MCP Blender a été rapporté
indisponible alors que le démarrer tenait en un script de cinq lignes. Recette
dans la section Blender ci-dessus.

## Panneau composé : ce que cette session a payé (2026-08-18)

**Égaliser les cadres n'aligne pas les contenus.** Rendre six boîtes de même
taille pendant que leur contenu reste centré *aggrave* la lecture : les cadres
donnent une référence et les innards ratent de 5 mm. Un motif répété se
construit **une fois** avec ses créneaux déclarés, chaque instance se remplit
dedans. `slots()` pour les colonnes d'un rang, `same()` pour largeur et hauteur
du rang, `justified()` pour une tête à gauche et une queue au bord droit.

**Le centrage produit du vide ET du désalignement**, en même temps. Une cellule
centrée avale toute différence de largeur dans ses propres marges. Défaut :
calé. L'exception unique est une légende de groupe, qui se centre sur ce qu'elle
nomme — sinon `OCTAVE` sous deux caps se lit comme la légende du cap de gauche.

**Une cellule est la pièce, pas sa légende.** Élargir la cellule pour loger le
mot centre le corps dans son propre mot : `MODEL` sortait à 7,57 mm du bord
quand les lampes au-dessus étaient à 6,00. L'œil aligne des corps.

**Une colonne doit proposer sa largeur à ses lignes**, sinon une ligne justifiée
n'apprend jamais que la boîte a grandi. `stretch()` rembourre l'espace où on
pose une cellule et laisse la cellule à sa taille — l'appeler sur une boîte puis
lui demander `grow` ne fait rien du tout.

**Une réservation de ligne se mesure sur la fonte**, pas sur la hauteur de
capitale : une lettre ronde dépasse de 3 % (`PIANO` fait 0,16 mm de plus que
`HEAVY` en Arial Narrow), assez pour manger un cinquième d'un dégagement de
1,5 mm. Et l'encre mesurée ne doit pas servir de réservation : la barre oblique
d'`AMP SIM / EQ` rendait son entête plus haut que celui de `MOD 1` et poussait
trois rangs.

**Une taille de police n'est pas une hauteur de capitale.** Demander `5 mm` à un
rasteriseur donne 3,6 mm de capitale — l'em vaut la capitale divisée par le
ratio mesuré de la fonte (0,715 pour Arial Narrow).

**Remplir une bande en gonflant ses boîtes, c'est fabriquer du vide.** Une bande
avec du reste est une bande dont le contenu n'est pas fini ; la réponse est le
contenu, ou un panneau plus court.

**Un bloc se couche, il ne s'empile.** Plus de contrôles = plus large. Empilé,
un bloc à cinq knobs impose sa hauteur à toute la bande.

**Juger un panneau entier à 2000 px, c'est ne rien voir.** Les fautes vues par
l'utilisateur en une seconde étaient toutes sous mon seuil. Croper chaque
section à l'échelle du rendu (`p['x']*sx` depuis `panel_openings.json`) et
juger là.

**Une photo ne se lit pas sur un seul cadre.** Deux photos disaient « les
groupes sont des filets », la troisième « ce sont des plaques pâles » — les deux
existent. Même règle que pour un format binaire : balayer tous les échantillons.

**Et une photo dit la forme, pas la fonction.** Copier le complément de
contrôles du Stage a mis cinq knobs sur un bloc qui en a un. La liste vient de
`docs/effects-spec.md`.

**Patch multi-ligne : passer par l'outil Edit, pas par `python - <<'PY'`.**
Une douzaine d'échecs dans la session du 2026-08-18 — `unterminated f-string
literal`, `newline in constant`, `empty character constant` — tous nés d'un
`
` ou d'une apostrophe traversant le heredoc. Le heredoc reste bon pour un
remplacement court et sans échappement.

**Le cwd du shell persiste entre appels.** `cd build` deux fois de suite depuis
`build` donne `cd: build: No such file or directory`, et la commande chaînée
derrière tourne quand même au mauvais endroit. Chemins absolus ou `cd
/c/dev/nord-vst` en tête.

**`bpy.ops.mesh.primitive_cube_add(size=1.0)` fait un cube d'une unité, pas de
deux.** Mettre `scale = dimension * 0.5` construit donc la moitié de la pièce.
Les bandes sont sorties à 480 mm sur une bande de 960, et le cap de fader à
8.3 x 5.0 : son sprite gardait le bon rapport, donc le panneau ne montrait rien
— mais la pièce était **éclairée à la mauvaise taille**. Vérifié en une seule
requête dans la session Blender vivante, avant un rendu de 25 minutes.

**`bpy.ops.object.transform_apply` opère sur la sélection, pas sur l'objet
actif.** Ajouter un cube pendant que le précédent est encore sélectionné
rescale les deux. Toujours `select_all(action='DESELECT')` d'abord.

**`knob_check.py` ne tourne pas ici : `ModuleNotFoundError: No module named
'scipy'`.** Les autres instruments (`profile_check`, `grain_check`,
`shadow_check`, `verify_assets`, `panel_check`, `fader_check`, `layout_check`)
n'ont besoin que de numpy et PIL. Ne pas conclure d'un knob non vérifié qu'il
est vérifié.

**Deux peintres différents ne se comparent pas au centroïde.** Le panneau
skinné contre le panneau dessiné rend 18 ouvertures « shifted », toutes des
knobs, à 1.0–1.4 mm : c'est **l'ombre de contact**, qu'un knob rendu porte et
qu'un cercle dessiné n'a pas. Monter le seuil d'encre empire — à 70, les pièces
pâles du dessin disparaissent et 78 ouvertures divergent. La feuille skinnée se
vérifie contre **la table**, pas contre l'autre peintre : `painter_check.py
--table`.

**Une mesure prise à travers un hôte mesure l'hôte.** Le ticket 08 avait
conclu qu'un instrument hébergé ne publie qu'un paramètre — lu dans Ableton
Live. Par VST3, le même plugin en publie **2443**. Rhodes Anthology : 41 dans
Live, 3081 par VST3. Toute la section Piano avait été jugée hors d'atteinte
là-dessus. `tools/plugin_scan.cpp` mesure sans DAW.

**Un test qui compare un fichier généré à lui-même passe toujours.**
`panel_params_test` a été étalonné en supprimant un contrôle de la table : PASS.
L'en-tête et la liste d'ouvertures sortent du même passage, donc la ligne
manquait des deux côtés. L'étalonnage qui mord est celui qui casse la relation
testée — ici un id nommé deux fois. Au passage : JUCE accepte deux paramètres
de même id sans rien dire.

**Une photo sans échelle en a une : la pièce mesurée d'à côté.** Le fader Nord
a été lu en unités de capuchon dans le même cadre — les deux photos diffèrent de
1.7x en px/mm, le ratio non. Le capuchon standard se reconnaît à son rapport
1.85 ; les boutons larges sous ACOUSTICS font 1.58 et sont une autre pièce.
Auto-test gratuit : le petit côté du capuchon revient à 12.6 contre 13 déclaré.

**Ouverture et empreinte ne sont pas le même rectangle.** Le fader se découpe à
4.5 mm et son bouton en fait 16.6 : dimensionner la cellule sur la découpe fait
entrer le voisin dans la course.

**Un vide se mesure, il ne se regarde pas.** `layout_check` a une classe
`hole` : le plus grand rectangle d'une section qu'aucune encre n'atteint, seuil
= le plus petit groupe du panneau lui-même. Étalonnée sur les quatre photos du
Stage 4 (même algorithme, dalle = non-rouge, encre = distance à la couleur
modale) : le pire trou du matériel fait **~4 %** d'une section, stable du seuil
26 au seuil 60. Le panneau en était à 27 %.

**Répartir n'est pas étirer.** Gonfler une plaque pour remplir une bande
fabrique du vide *dans* un groupe — trois fois faite, trois fois annulée. Le
mou va *entre* les groupes, là où le matériel le met, et s'arrête un pas de
grille avant ce que le vérificateur appelle un trou.

**Ne pas empiler des plaques à la main avant le packer.** Une bande est aussi
haute que sa plaque la plus haute : `col(library, browser)` lui a donné une
plaque de 402 x 162 sur une bande où rien d'autre ne dépasse 60, et trois de ses
colonnes se sont retrouvées à 42 mm de haut dans 162. Séparées, la bande tombe à
140 et tous ses trous disparaissent.

**Les angles morts d'un vérificateur se déclarent.** `layout_check` a gagné une
classe `misaligned` qui regroupe par suffixe d'id dans des boîtes de même
taille — donc elle ne voyait **ni les lampes** (chaque suffixe diffère, aucune
famille ne se forme) **ni la sérigraphie** (absente de `openings`). Elle a
répondu PASS deux tours pendant que l'utilisateur pointait des lampes
désalignées. Un vérificateur qui rend PASS doit pouvoir dire ce qu'il n'a pas
regardé.

**Mesurer le correctif à l'endroit de la plainte.** Appliquer `justified()` à
LIST ne l'a pas déplacé — une colonne ne proposait pas sa largeur à ses lignes,
donc la règle n'atteignait jamais le site. Annoncé corrigé, il ne l'était pas.
Après chaque correction visuelle, imprimer le nombre dont la plainte parlait.

## Densifier un panneau : ce que la deuxième moitié du 2026-08-18 a payé

**Une statistique peut monter pendant que l'objet se dégrade.** Sept tours à
optimiser la couverture — balayage de largeur de bande, module de plaque,
colonnes équilibrées, plaques étirées pour remplir — ont fait passer la
couverture de 32 % à 61 % et **rendu le panneau pire à chaque étape**. Une
plaque étirée au-delà de ce que son contenu peut absorber est une plaque vide,
et le compteur ne voit pas la différence. Tout a été annulé.

**Ce qui a marché tenait en une ligne et venait de la référence, pas du calcul :
la bande est la plaque.** Vingt-neuf petites plaques payaient chacune deux
paddings et une gouttière, et la somme de ces gouttières *était* le corps nu.
55,7 % → 9,0 % avec ce seul changement. Regarder ce que la référence fait
structurellement bat sept tours d'optimisation.

**« Ne pas remplir en étirant » était déjà écrit dans `compose_panel.py`, trois
fois, et je l'ai refait deux fois.** Une règle écrite n'est pas une règle
appliquée. Le finding est « non appliquée », pas « déjà connue ».

**Mesurer contre une référence installée avant de dire que c'est fini.**
Discovery Pro est sur la machine :
`~/Documents/discoDSP/Discovery Pro/Skins/Silver Haze/gui_20x.png`. Le compte
comparable est la fraction de pixels à la couleur du corps — `a.max(axis=2)<45`
chez lui, le rouge chez nous. Lui 27,4 %, nous 9,0 %.

**Annuler est un résultat.** Deux restructurations n'ont pas convergé dans la
session ; les livrer aurait été pire que l'état commité. `git checkout -- tools/`
et repartir du dernier état vérifié, en écrivant *pourquoi* ça a échoué pour que
la reprise ne le redécouvre pas.

**Un edit par `str.replace` sans `assert` est un edit qui n'a peut-être pas eu
lieu.** Trois fois de suite le rendu n'a pas bougé et j'ai cherché la cause dans
la géométrie ; l'ancre avait changé et le remplacement n'avait rien fait.

## 2026-08-19 — la classe de nombre qu'on n'avait jamais mesurée

**Toutes les pièces du panneau étaient mesurées ; aucun des espaces entre elles
ne l'était.** `CAP`, `KNOB`, `LAMP`, `FADER`, `LADDER`, `ROCKER` portaient tous
leur commentaire de provenance. `GAP`, `SNUG`, `NEAR`, `BOX_PAD`, `BLOCK_GAP`,
`TEXT_GAP` étaient tapés. Onze leviers de densité balayés n'ont **rien** donné —
padding, deux grilles de rangées, limites de colonne, largeur de bande dans les
deux sens, sérigraphie, largeur des moteurs, sections côte à côte, contenu
ajouté, navigateur réduit. Le douzième, `tools/spacing_check.py`, a donné
31,0 % → 34,4 % de couverture et quatre trous → deux. **La seule différence est
qu'il était mesuré.** Quand un balayage ne bouge pas, demander si le paramètre
balayé vient d'une mesure ou d'une frappe.

**Un balayage qui ne peut pas bouger son propre paramètre rapporte une
stabilité qui n'existe pas.** `BOX_PAD` balayé à 6,0 / 5,0 / 4,5 / 3,0 a rendu
quatre lignes identiques — parce que `boxed(title, inner, pad=BOX_PAD)` fige son
défaut **à la définition**. Assigner la constante du module après n'a aucun
effet. Avant de croire un plateau, vérifier que le bouton est branché.

**Un balayage laisse son dernier échantillon composé sur disque.** Une heure de
crops a mesuré un panneau de 798 x 607,5 pendant que le rendu était 996 x 445,5.
Recomposer avant toute mesure qui suit un balayage.

**Deux opérateurs comparés comme s'ils n'en faisaient qu'un.** Le 42,4 % du
matériel venait de pixels, notre 34,4 % de la table de géométrie — qui ne voit
ni l'ombrage rendu, ni le bord d'une plaque, ni les segments d'une échelle.
Même règle des deux côtés : 38,7 % contre 42,4. L'écart était de 3,7 points,
pas 8. Même faute que le mm²-par-contrôle (168 ouvertures de table contre
quarante comptées à l'œil sur une photo).

**Un instrument qui rend un nombre stable ne mesure peut-être rien.** Dix
rendus de sweep matériau à 0,477 à trois décimales : `clip_start` par défaut à
0,1 m, caméra à 0,08 m, **toutes les images noires**. Ouvrir une image avant de
croire une distribution.

**Un test d'alignement qui ne distingue pas deux dispositions n'est pas un
test.** Trois versions avant que `align_check` serve : centres seuls (toute
liste steppée fautive, 25 faux positifs), seaux de 1,5 mm (zéro partout),
distance exacte à la ligne la plus proche (zéro partout — six lignes par pièce
rendent la coïncidence quasi certaine). Ce qui marche : **regrouper le même
trait avec le même** — gauches avec gauches, milieux avec milieux. Étalonner en
comparant une disposition connue-mauvaise à sa correction.

**Les identifiants de blocs ne sont pas uniques.** L'id d'un bloc est son titre,
et PIANO comme SYNTH portent un UNISON, un KB ZONE, un OCTAVE et un LAYER.
Indexer par l'id lit le mauvais bloc — symptôme : un chiffre de la taille du
panneau entier dans une mesure par bloc (450 à 588 mm).

## 2026-08-19 — Blender, pièges payés

**`--factory-startup` jette les préférences, donc le device Cycles.** Tous les
rendus tournaient sur le processeur et rien ne le disait : 55 min à 3984 px
contre 6 min 46 avec le GPU. `scene.cycles.device = 'GPU'` ne suffit pas, il
faut activer les devices sur les préférences de l'addon. `button.use_gpu()`
essaie OPTIX, CUDA, HIP, ONEAPI, METAL et **imprime ce qu'il a pris**.

**Ne jamais deviner un Z.** `BAND_PROUD` puis `BAND_PROUD * 1.3` ont enterré la
sérigraphie dans les bandes, puis les noms de section dans les pastilles — deux
fois avec un nombre qui avait l'air juste. `panel.top_of()` / `stack_on()`
passent chaque coin de la bound box par la matrice monde.

**`transform_apply` avorte sur une courbe 2D** — `Rotation/Location cannot apply
to a 2D curve` — et il avorte **tout l'appel**, il ne saute pas l'objet. Filtrer
sur `obj.type == 'CURVE' and obj.data.dimensions == '2D'`.

**Un viewport a ses propres plans de coupe**, sans rapport avec ceux de la
caméra. Rendu correct sur disque, fenêtre noire : `space.clip_start`, pas
`camera.data.clip_start`.

**Le pont MCP meurt si le tuyau du shell se ferme.** Blender lancé avec sa
sortie dans un `grep` qui se termine : chaque requête suivante rend
`OSError: [Errno 22]` depuis la ligne de log de l'addon. Relancer détaché —
`Start-Process`, pas un pipe. Recette d'ouverture : `tools/blender/start_mcp.py`.

**Le spéculaire, pas le fill.** Le rouge du corps rendait délavé ; le document
d'état accusait le fill du rig. Balayé : fill de 0,01 à 0,0 déplace le ratio de
1,89 à 1,87 ; le spéculaire de 0,50 à 0,0 l'emmène à 2,36. La réflexion
spéculaire d'un diélectrique est blanche, donc sur une peinture presque pure
rouge elle atterrit entièrement dans les deux canaux que la peinture n'a pas.

**Un balayage classe, il n'étalonne pas.** À 320 px avec `ink=0` le spéculaire
choisi lisait 2,22 / 0,35 / 0,38 contre 1,75 / 0,30 / 0,33 sur la vraie tôle.
Choisir sur le balayage, lire le chiffre sur le rendu réel.

**Une tôle qui cuit sa sérigraphie périme en silence**, et l'aspect ne suffit
pas à le voir : les pastilles et une liste inversée n'ont bougé aucun
millimètre. `panel.py` écrit un sha256 de la table à côté du rendu et
`sprite_check` le compare. Deux fois cette session une tôle périmée s'est fait
prendre pour un défaut ailleurs — dont une correction juste annulée à tort.

## 2026-08-19 — frictions de session, et ce qu'elles disent

**Un niveau calé sur une seule photo est calé sur un bout de distribution.** Le
cap noir a été résolu à trois décimales contre `stage4_program.webp` — 0,0036
d'albédo pour 18 sRGB contre 17 photographié. Lu sur quatre cadres, le même cap
du même instrument donne **16, 11, 16 et 39**, soit 0,22 / 0,32 / 0,65 de sa
propre plaque : un facteur trois. La photo ne détermine pas ce niveau, elle en
donne une plage, et l'utilisateur a vu en une seconde que le bas de la plage
rend le bouton invisible. `tone_check` lit plusieurs cadres maintenant et
répond « dans la plage » plutôt qu'un rapport à une médiane — un rapport à la
médiane signale un choix délibéré comme une erreur.

La règle du dépôt existait déjà et disait exactement ça pour les formats et pour
les photographies. Elle a été enfreinte avec une justification qui sonnait
bien : *un seul cadre, un seul opérateur, pas de dérive entre cadres à
expliquer*. La dérive entre cadres n'est pas un bruit à éliminer, c'est la
mesure.

**Le look-dev fait en headless ne voit pas ce qu'il casse.** Toute cette passe
de matériaux s'est faite en lots de 12 secondes, en lisant des médianes de
plateau. Le `CLAUDE.md` du dépôt dit que le look-dev se juge dans le Blender
ouvert et que le headless ne sert qu'à régénérer les assets. Ce qui a échappé
aux médianes : le cap au bon niveau et sans arête lit comme un trou dans la
tôle. Un chiffre juste sur une surface isolée ne dit rien de la pièce posée sur
son panneau.

**Et une boucle de rendu qui jette sa sortie rapporte la boucle, pas le rendu.**
`for f in ...; do blender ... >/dev/null 2>&1; echo "$f"; done` a imprimé trois
succès pendant que `button.py` avait une `SyntaxError` — un commentaire à qui il
manquait son `#`. Seul l'horodatage du sprite l'a dit, deux rendus plus tard.
Compter ce que le rendu a écrit (`grep -c '^wrote'`) et le vérifier, jamais faire
confiance au code de sortie d'un pipeline dont la sortie est jetée.

**Un appel MCP qui lance `main()` fige Blender.** Construire la tôle — 310
courbes de sérigraphie — plus rendre, dans un seul `execute_blender_code`, met
la fenêtre à 8 Go et « ne répond pas » pendant des minutes, et chaque appel
suivant rend `Blender connection timed out`. Le skill `blender-mcp` le dit :
un appel = une étape. Construire par morceaux, rendre à part.


**Une règle écrite dans `CLAUDE.md` n'est pas une règle appliquée, et c'est la
deuxième fois.** Le fichier dit « le look-dev se fait dans le Blender ouvert,
via le MCP ; le headless ne sert qu'à regénérer les assets d'une commande ».
J'ai pris trois décisions de look-dev — spéculaire, grain, rouge du corps — à
coups de rendus headless de 20 à 55 minutes, jusqu'à ce qu'Antoine demande
« tu es encore en headless plutôt que d'utiliser le mcp ? ». Le finding est
« non appliquée », pas « déjà connue ». Basculé sur le MCP : cinq variantes de
matériau en quelques secondes.

**Un temps de rendu anormal est un symptôme, pas une donnée.** 55 minutes pour
une tôle m'ont paru normales pendant toute la session. Antoine a dû demander
« encore l'impression que tu render avec mon cpu plutôt que mon gpu ». Vérifier
le device **avant** d'accepter une durée, et le faire imprimer par l'outil.

**Piloter l'application de quelqu'un sans qu'il voie rien.** Je travaillais dans
des scènes jetables que je créais, rendais et supprimais ; sa fenêtre restait
sur le cube par défaut. « pourquoi je vois pas ce que tu fais dans blender ? »
Laisser la scène, basculer la fenêtre dessus, rendre en `INVOKE_DEFAULT` pour
que la fenêtre de rendu s'ouvre chez lui.

**« Gate verte » n'est pas « ça a l'air juste ».** J'ai rapporté PASS comme un
verdict ; il a répondu « je vois encore pleins d'incohérences visuelles » avec
quatre crops, dont trois défauts réels qu'aucun instrument ne regardait —
pastille coupée par le châssis, libellés de fader à 5,85 mm de leur fader,
titres décalés de 3 mm sur les 33 blocs. Un panneau se juge au crop, et un
PASS ne dit que ce que l'outil a regardé.

**La question qui a débloqué onze leviers morts n'était pas technique.**
« tu peux établir des règles d'espacement et de padding à partir des
références ? » — personne n'avait demandé *quelles classes de nombres* étaient
encore non mesurées. Les pièces l'étaient toutes ; les espaces, aucun. À poser
tôt : lister ce qui est mesuré, et ce qui reste tapé.

**Cinq instruments crus avant d'être étalonnés dans une seule session** — sonde
de grain sur images noires, `align_check` en trois versions fausses, couverture
en géométrie contre pixels, mm² par contrôle avec deux règles de comptage,
balayages incapables de bouger leur paramètre. Le test d'étalonnage est
toujours le même et il coûte une minute : **l'instrument distingue-t-il un cas
connu-bon d'un cas connu-mauvais ?**

## 2026-08-19 — rendu fenêtré via MCP, et l'étape que la reconstruction saute

**`INVOKE_DEFAULT` sous `temp_override(window=…)` lance bien un rendu fenêtré
visible chez l'utilisateur** — la fenêtre `temp` s'ouvre et le job tourne. Mais
`bpy.data.images['Render Result'].size` reste `[0, 0]` même rendu fini : lire
le résultat par `save_render(path)`, et la fin de job par
`bpy.app.is_job_running('RENDER')`, jamais par la taille de l'image.

**Reconstruire la tôle par morceaux via MCP tient en six appels sans figer**
(plate/punch, bands+tabs, silk×2, rig+caméra, rendu) — mais `main()` fait une
chose de plus que les fonctions qu'on rejoue : `paint(sheet, matte('panel',
BODY, 0.58, sheen=0.0))` vers la ligne 801. Sautée, la tôle sort grise et le
monde sans rouge, et rien ne le dit. La matière du corps est une étape, pas un
effet de bord de `plate()`.

**`sensor_fit` AUTO applique `ortho_scale` au plus grand axe de RÉSOLUTION.**
Toutes les tôles d'avant étaient paysage, donc « scale = largeur » tenait par
accident ; le premier panneau portrait a cuit sa sérigraphie à 4,32 px/mm sous
un blit à 4,0. Épinglé `HORIZONTAL` dans `camera()` de `tools/blender/panel.py`.
Symptôme : silk uniformément trop grande et dérivant du centre, pièces bien
placées par-dessus.

## Un agent externe a écrit dans la scène Blender sans la lire (2026-08-19)

Une session travaillant depuis `C:\dev` a poussé des réglages de rendu dans le
Blender connecté — `BLENDER_EEVEE`, AgX, 1920×1080@100%, `film_transparent=False`,
exposure 0 — **après** que cette scène soit devenue le panneau (faceplate, bandes,
world « room »), en croyant nettoyer son propre rig de mesure parti avec l'ancien
.blend. Les valeurs précédentes n'ont pas été lues, donc pas de restauration :
si un rendu skinné sort bizarre, vérifier moteur/transform/résolution avant de
chercher ailleurs. Les scripts qui fixent leurs réglages eux-mêmes (`panel.py`,
`render_assets.py`) sont immunisés ; un rendu lancé à la main depuis l'UI ne
l'est pas. Le MCP Blender est un canal partagé entre sessions : ce qui y est
connecté n'est pas forcément la scène qu'on a laissée.

## Le panneau va au Nord Stage 4, en 3D perspective calquée (2026-08-20)

Bascule majeure, chartée dans `.scratch/stage4-3d/`. Le panneau reproduit
désormais le **Nord Stage 4** (plus l'Electro 6) en fonction et en forme, rendu
en **3D perspective** à l'angle de la photo produit, positions **calquées** sur
l'artwork vectoriel plat du manuel — pas calculées bottom-up.

**Les photos de référence Stage 4 sont légèrement PLONGEANTES, pas de face.**
Erreur naturelle payée cette session : lu « orthographique » parce que le cadre
extérieur de `stage4_layer_effects.webp` est un rectangle axis-aligné (rouge de
x=0 à x=1199 sur chaque rangée). Mais les knobs montrent un **dessus elliptique**
(aplati vertical) ET une **paroi latérale** sous la face — signature d'une vue
plongeante douce (~15-25°). Un rectangle qui reste rectangle sous inclinaison =
rotation autour de l'axe **horizontal**, donc **un seul angle**, pas une
homographie 8-DOF. Le « 3D » = le tilt révèle dessus et parois des pièces
extrudées, déjà modélisées. Détail dans le ticket `01-camera-angle`.

**L'artwork PLAT (orthographique, net) s'extrait du manuel, pas de la photo.**
`stage4_panel_flat.png` et `flat_layer_effects.png` (dans `content/reference/
stage4/`, non versionné) sortent du **manuel Stage 4 v1.6x Edition N, page 9
(2 OVERVIEW)** — un diagramme **vectoriel** du panneau. Recette : `py -3.13`
+ `pymupdf`, `page.get_pixmap(dpi=600, clip=<bbox du cluster de vecteurs>)`.
C'est la vraie base de calque : positions 2D exactes, sans distorsion de photo.
URL manuel dans `.scratch/stage4-3d/map.md`.

**La détection auto de contrôles sur les images de référence patauge.** Trois
tentatives à zéro knob : les knobs ont des dégradés et un pointeur clair, un
seuil « sombre » attrape le fond ou rate le corps, et `cv2` n'est pas installé
(scipy oui). Ne pas repartir sur de la détection par seuil ; lire les positions
à l'œil sur l'artwork plat, ou croper et mesurer une pièce isolée.

**Le calcul bottom-up des positions dérive et ne calque jamais.** Le modèle
`row`/`col` + constantes d'écart mesurées produit un layout ~56-80 mm plus large
que le matériel, et l'utilisateur l'a rejeté trois fois (« rien n'est aligné »,
« comment tu calcules les écarts »). Sa méthode, à suivre : **calquer** — deux
fichiers qui se superposent sans friction — puis scaler en pixels. Les positions
se **tracent** sur la référence, elles ne se recalculent pas.

**Les numéros 0..10 autour des knobs sont devenus des crans** (ruling
utilisateur). `dial_ticks(cx,cy,d)` dans `compose_panel.py` rend la géométrie ;
chaque moteur (mockup, à venir `panel.py` + `PanelPainter`) la dessine depuis le
flag `scale` du knob. Rétrécit la cellule du knob (l'échelle des chiffres la
gonflait). **Encore à faire côté tôle** : `panel.py` (relief) et `PanelPainter`
(repli plat) ne dessinent pas encore les crans — knobs sans graduation au rendu.

## 2026-08-21 — le calque marche par instrument, et l'angle est frontal

**La détection auto de contrôles MARCHE sur le vector plat — corrige le conseil
« lire à l'œil ».** La note plus haut (« détection auto patauge, lire à l'œil »)
vaut pour les **photos** (dégradés, ombres), pas pour l'artwork **vector propre**.
`tools/flat_trace.py` lit `flat_layer_effects.png` par composantes connexes :
la grande carte grise, puis les **trous** dans la carte, chaque trou classé par
forme — rond = knob, rect rempli = rocker, petit dot coloré = LED. 14/14 knobs
détectés à une seule taille (d=60px, circ 1.00). Deux discriminants qui font
tout : un knob est neutre (chroma bas) là où une LED est saturée ; un rocker est
un rect **rempli** (fill≥0.6) là où le texte silkscreen est un trait (fill bas).
`scipy.ndimage` suffit, `cv2` toujours pas installé.

**L'angle du panneau est ~0° FRONTAL, pas 15-25° perspective — corrige la
section 08-20.** Dialé dans le Blender ouvert (16° → 5° → 3° → 0°) contre la
photo, et vérifié sur les produits pro : Arturia `Juno6VBody.png` rend le panneau
**de face**, la photo Nord est quasi-frontale. Le « 3D » que l'œil lit (ellipse
du dessus, paroi) est la **lumière** (ombre du rig + highlight du cap), pas le
tilt. Conséquence : la vérif reste **flat** (pas d'homographie), et le levier
passe de la caméra au **rig lumière + les pièces**. Tickets `01-camera-angle`
(révisé) et `02-verification-perspective` (résolu).

**La scène `.blend` interactive peut être plus vieille que `panel_openings.json`
— nouveau canal du piège « artefact plus vieux que sa source ».** La scène
ouverte portait encore la sérigraphie **Electro 6** (« EFFECT 1 », « SPKR / COMP »)
alors que la table était passée au Stage 4 depuis longtemps. Reconstruire dans
le Blender ouvert : `panel.main()` avec `button.render` monkeypatché en no-op
(sinon un rendu Cycles de 25 min). Sûr parce que **tout est scripté** —
`button.clear()` vide objets/mesh/matériaux/lights/caméras, puis
plate/punch/bands/silkscreen + `button.matte()` (matériaux) + `scaled_rig()` →
`button.light_rig()` (rig) + `camera()`. Rien de manuel n'existe, donc rien n'est
perdu.

**`execute_blender_code` timeout sur un build long, mais la construction finit.**
`panel.main()` (les booléens de perçage sur 173 ouvertures) dépasse le délai MCP
et rend une erreur « connection timed out » — mais Blender continue et termine.
Ne pas relancer (ça re-`clear()`) : re-interroger `get_objects_summary` ; s'il
répond, la scène est reconstruite (datablocks réindexés = preuve).

**Projeter une ouverture mm sur un rendu : caler l'affine sur une bande.** Les
openings sont en mm (origine haut-gauche, y vers le bas) ; `panel.MM`=0.001.
world = `(mm_x*MM - W/2, -(mm_y*MM) + H/2, z_top)` — coefficient = `MM`, vérifié
en calant sur la bbox monde de `band_LAYER EFFECTS` vs son bbox mm dans
`data['panels']`. Puis `bpy_extras.object_utils.world_to_camera_view` →
px = `(u*W, (1-v)*H)`.

**Le strip knob de production était périmé, et `knob_check` ne le voit pas.**
`content/skin/rendered/knob_medium@2x.png` (18:32) est plus vieux que le rig
`button.py` (19:04) → il rend **gris** là où le knob actuel (rendu à l'instant)
est **noir profond**. `knob_check` lit ce strip mais ne mesure que la *position*
(diamètre, flûtes, pointeur inner/outer) — la **couleur** et la **largeur du
pointeur** sont ses angles morts (il le déclare). D'où : régénérer le strip
propage la matière ; et `pointer_width` a pu rester à **1.05 mm, 2× trop large**,
sans qu'aucun check ne le prenne. Mesuré à 0.65 mm sur la photo en isolant le
marqueur du highlight — pour chaque bearing, prendre le **min de clarté sur la
bande de rayon 0.45..0.80 R** (le marqueur reste clair sur toute la bande, le
highlight ne l'est qu'à grand r). Une première mesure brute a donné 0.11 et
pointait à l'envers : le marqueur DOIT être séparé du spéculaire avant d'être
mesurable. TODO : intégrer cet opérateur dans `knob_check`.
