# Porter tous les effets du Nord Stage 4

Type: implementation
Status: done (2026-11-29 pour LAYER EFFECTS ; GLOBAL et STAGE type 6 ensuite) ; restes en fin de ticket
Décidé par: ADR 0001, amendé par ADR 0002 (source : routines firmware d'abord)

## Question

Porter le DSP de tous les blocs d'effets du Stage 4 (modèle de params : ticket
06), effet par effet, chacun derrière une gate de mesure. Chaque effet livre :
une source portée, un harnais de rendu headless, une gate qui mesure une quantité
objective depuis l'audio et la compare à une cible, et le chemin d'échec de cette
gate observé.

**Source, depuis le 2026-11-25 (ADR 0002) : la routine du firmware Stage 4 quand
elle existe**, telle que nd-matrix-1 l'a rétro-ingénierée et portée en Rust, et
vérifiée contre son oracle SHARC qui exécute les vraies images DSP. Sinon, la
source open-source générique prévue par l'ADR 0001 (`juce::dsp`, setBfree,
Guitarix, Dragonfly).

Fait (spikes, `.scratch/nord-plugin/fx-spike/`) : **rotary** (setBfree, vert) et
**phaser** (`juce::dsp`, port + mesure vert). Le phaser est à refaire depuis la
routine PHAS 0 ; le rotary reste sur setBfree (voir la table).

## Ce que nd-matrix-1 fournit, et ce qu'il ne fournit pas

Lu le 2026-11-25 dans https://github.com/ymatrix1/nd-matrix-1 (branche `main`) :
`docs/specs/effects-and-routing.md` en entier, `docs/ARCHITECTURE.md`,
`docs/specs/sharc-core.md`, `crates/nord-core/src/fx/mod.rs`, et l'en-tête des
31 fichiers `crates/nord-core/src/fx/fw_*.rs`. **Le code des routines lui-même
n'a pas été lu** (`fw_*_data.rs`, `fw_*_dense.rs`, `fw_*_tables.rs`,
`fw_map.rs`, les tests golden) : les valeurs numériques des lois sont donc citées
par leur fichier, pas recopiées.

- **Ce que c'est.** Un moteur Rust haut niveau. Beaucoup de routines d'effets y
  sont des ports de routines firmware, identifiées par leur adresse SHARC. Chacune
  est vérifiée « word for word » contre un oracle (`crates/nord-sharc`) qui exécute
  l'image DSP `FX` extraite de l'update OS v1.66 de l'utilisateur. L'oracle n'est
  pas temps réel, et il n'est pas lié au plugin : « only derived values leave
  them » (ARCHITECTURE, D20).
- **Ce que « vérifié » veut dire là-bas.** Le port égale la routine émulée, avec
  une tolérance typique de 5e-6 à 1e-3 du pic, sur 500 à 4 600 scénarios
  aléatoires. **Ce n'est pas une comparaison au matériel** : la seule mesure
  contre un vrai Stage est la fréquence du PUMP, relevée sur une vidéo (2,10 Hz
  contre 2,11). Le simulateur SHARC lui-même est validé contre le simulateur ADI
  CCES, avec 18 cas restés ouverts sur 49 722.
- **Les courbes 0–127 viennent avec.** Chaque port porte la loi qui transforme la
  valeur stockée en mots DSP (rate, depth, mix…), avec la provenance de cette loi :
  VERIFIED (mots relevés sur le firmware), EMPIRICAL (interpolé entre des relevés)
  ou ASSUMED. C'est la réponse à la question laissée hors périmètre par la map
  `.scratch/ns4p-import/`.
- **Taux interne.** Les routines tournent à **43 402,34 Hz**, le taux du DSP, et
  souvent par blocs de 2 ou 4 frames. Un port doit soit tourner à ce taux puis être
  rééchantillonné, soit recalculer ses coefficients pour le taux de l'hôte. Sinon
  les fréquences sont décalées d'environ 1,106 à 48 kHz (`fw_eq.rs`).
- **Conflits internes.** Ses docs se contredisent sur plusieurs points : quels
  ports sont actifs par défaut (le texte daté D173 du 2026-11-20 contre des textes
  plus anciens), le cabinet de l'ampli, les paramètres Mid de l'EQ, Ensemble et
  Spin. Son propre plugin fait toujours tourner le Mod 2 moteur, pas le port
  firmware. Chaque ligne ci-dessous cite le texte le plus récent, et **se
  revérifie dans le code avant le port**.

## Table effet → source → gate

Source : **FW** = port de routine firmware (adresse SHARC) ; **MOTEUR** = réécriture
propre à nd-matrix-1, sans routine firmware ; **GÉN** = source générique de l'ADR
0001. Oracle : la vérification de nd-matrix-1 contre l'émulateur. Courbe : la loi
0–127 et sa provenance. Fichiers sous `crates/nord-core/src/fx/` sauf mention.

| bloc | effet | source | fichiers nd-matrix-1 | oracle | courbe 0–127 | gate |
|---|---|---|---|---|---|---|
| Mod 1 | A-PAN | FW 0x122D93 | `fw_autopan.rs`, `fw_mod1.rs` | 1 000 scénarios + trace, tol. 5e-6 | rate `12800 + 16384 v`, depth `v/508` ou `v/127` : mots VERIFIED | taux LFO + loi rate→Hz |
| Mod 1 | TREM | FW 0x122C39 | `fw_allpass.rs`, `fw_mod1.rs` | 2 500 scénarios, tol. 5e-6 ; rôle « tremolo » EMPIRICAL | rate comme A-PAN ; depth `v/254` : VERIFIED | taux LFO + profondeur |
| Mod 1 | RM | FW 0x1239D0 | `fw_rm.rs`, `fw_mod1_rest.rs`, `fw_mod1_dense.rs` | word for word | 11 points VERIFIED, linéaire entre (EMPIRICAL) ; phase en 44 nœuds | raies à f ± fc |
| Mod 1 | A-WAH | FW 0x123E9B | `fw_awah.rs`, `fw_mod1_rest.rs` | word for word | rate en 44 nœuds | fréquence de résonance suivant l'enveloppe |
| Mod 1 | WAH | FW 0x123DD2 | `fw_wah.rs`, `fw_mod1_rest.rs` | word for word | 11 points (`fw_mod1_data.rs`) | fréquence de résonance balayée |
| Mod 1 | PUMP | FW 0x122D2C | `fw_pump.rs`, `fw_pump_clock.rs` | word for word ; **seule mesure matériel** : 2,10 Hz contre 2,11 | sync `N = 32 / beats` (D149) | enveloppe de gain périodique au tempo |
| Mod 2 | PHAS (0 et 1) | FW 0x12379B / 0x1238FC | `fw_phas0.rs`, `fw_phas1.rs`, `fw_mod2_law_stage.rs` | word for word | PHAS 0 bilinéaire VERIFIED à 1,3e-7 ; PHAS 1 en 44 nœuds | taux de balayage (gate existante) |
| Mod 2 | FLANG | FW 0x12348D | `fw_flang.rs`, `fw_mod2_law_stage.rs` | word for word | loi jointe amount × rate VERIFIED à 1e-7 | taux LFO + espacement des notches |
| Mod 2 | CHOR (soft, variation) | FW 0x122E24 / 0x122F77 | `fw_chorus4.rs`, `fw_chorus.rs`, `fw_mod2.rs` | soft : 500/500 scénarios ; la variation n'est testée qu'en chaîne (EMPIRICAL) | rate `12800 + 4096 v` VERIFIED ; mix `min(0.707, 0.0111339 v)` VERIFIED | taux LFO (centroïde) + délai moyen |
| Mod 2 | VIBE | FW 0x123C84 | `fw_vibe.rs`, `fw_vibe_stage.rs` | word for word ; mots du type 7 EMPIRICAL (OQ21) | depth `v/128`, rate VERIFIED aux 11 points | taux LFO |
| Mod 2 | ENS | FW 0x123A7B | `fw_ens.rs`, `fw_mod2_law_stage.rs` | word for word | 44 nœuds VERIFIED, linéaire à 0,7 % près | taux LFO + délais des 3 voix |
| Mod 2 | SPIN | FW 0x123557 | `fw_spin.rs` | word for word | 44 nœuds VERIFIED | taux LFO |
| Amp | TWIN, JC, SMALL (et II) | FW drive 0x1228CF, cabinet 0x122A1D | `fw_amp_drive.rs`, `fw_amp_stage.rs`, `fw_cabinet.rs`, `fw_cabinet_taps.rs` | contre golden : TWIN 1,4e-6 du pic, JC 1,7e-4 ; cabinet FIR 400 taps = mots de l'oracle | drive `v/127` ; mots par type VERIFIED | **THD + réponse du cabinet** (le cas dur de l'ADR 0001 a désormais une source) |
| EQ | Bass, Treble, Mid, Mid Freq | FW tone stack 0x1243F4 | `fw_eq.rs`, `fw_tone_stack.rs`, `fw_eq_tables.rs` | « bit exact » contre l'oracle | gain `0,25 dB` par pas ASSUMED ; Mid Freq 128 pas de 200 Hz à 8 kHz EMPIRICAL ; mid joint ASSUMED | réponse en fréquence |
| Amp/EQ | LP24 / HP24 | FW 0x124EFA | `fw_lp24.rs`, `fw_lp24_tables.rs` | 4,7e-7 ; réponse à 0,0018 dB près sur 54 réglages | cutoff et résonance VERIFIED à chaque index | réponse en fréquence |
| Comp | normal | FW 0x120630 | `fw_compressor.rs` | 2 100 scénarios, 2,1e-7 | seuil `-36 v/127`, makeup `1 + 5,72 (v/127)^2` : mots VERIFIED, rôles EMPIRICAL | courbe de réduction |
| Comp | fast | **aucune** : le firmware ignore le bit (`kCmpResponse` « no DSP effect ») | — | — | — | aucune : à trancher, voir plus bas |
| Delay | temps libre | FW (loi) 0xC010C514 | `fw_delay_time.rs`, `fw_delay_table.rs` | loi d'écho VERIFIED à l'oracle | 14 bits, table de 1 501 entrées ; 1,416 s à 20 ms | temps de delay (autocorrélation) |
| Delay | sync tempo | FW (loi) | `fw_delay_sync.rs` | moitié ARM VERIFIED ; passage au DSP ASSUMED | 17 divisions VERIFIED | temps au tempo |
| Delay | feedback, mix | FW (mots) ; routine 0x1206B0 exportée mais pas câblée | `fw_delay.rs` | routine : 4 600 scénarios | feedback `v/127` ; send `min(1,(v/64)^2)`, dry `min(1,(2-v/64)^2)` | décroissance + niveau du mix |
| Delay | analog, ping-pong, filtres LP/HP/BP | **MOTEUR** | non nommés (`delay.rs`) | aucun | ASSUMED | reste GÉN (`juce::dsp`) |
| Delay | effets ENS, VIBE, CHOR, FLAM, SPACE | **MOTEUR** | non nommés | aucun | tout ASSUMED | reste GÉN |
| Reverb | SPRING (et variation) | FW wrapper 0x12417E, cœur 0x123F61 | `fw_reverb.rs`, `fw_rvb_*.rs` | 3 000 appels, chemin 40 bits ; chemin f32 à 95–120 dB sous le signal | send/dry `x^2 (2 - x)` sur 128 valeurs VERIFIED | **RT60 + résonances** (le cas dur de l'ADR 0001 a désormais une source) |
| Reverb | BOOTH, ROOM, HALL, CATH (et variations) | FW wrapper 0x120FDB, cœur 0x120D8A | `fw_rvbm.rs`, `fw_rvbm_*.rs` | 3 600 appels par type ; trace 9 660/9 660 | mots par type capturés ; amount entre les captures ASSUMED | RT60 |
| Reverb | STAGE | FW pour la variation (type 7) seulement ; le type 6 n'a pas de capture | `fw_rvbm.rs` | comme BOOTH pour le type 7 | — | RT60 ; le type 6 reste GÉN |
| Reverb | DARK / BRIGHT | FW (deltas de couleur, types 2 à 11) | `fw_rvbm_colors.rs` | **aucun passage oracle** ; mots relevés à l'exécution ARM | VERIFIED (mots) | réponse en fréquence de la queue |
| Rotary | Leslie | FW 0x1256AD existe, mais anneau ASSUMED et **opt-in** chez eux ; leur défaut est un moteur Model 122 | `fw_leslie*.rs` | « bit for bit » sur le chemin 40 bits | vitesses en mots VERIFIED | **reste setBfree** (déjà vert) ; le port FW n'est à reconsidérer que si setBfree échoue à l'oreille |

## Ce qui reste sans source firmware

Ces effets restent sur la source générique de l'ADR 0001, avec sa gate de
comportement réglé :

- Delay : analog, ping-pong, filtres LP/HP/BP, et les effets de feedback ENS, VIBE,
  CHOR, FLAM, SPACE. Aucun port firmware documenté ; la routine 0x1206B0 a un
  filtre d'amortissement qui n'est rattaché à aucun type de l'interface.
- Reverb STAGE type 6 : aucune capture.
- Comp fast : le firmware ignore ce bit, d'après nd-matrix-1. **À trancher** :
  reproduire le Nord (un bouton sans effet) ou donner au bouton un effet que le
  Nord n'a pas. Ce ticket ne le décide pas.
- Rotary : setBfree, par choix (voir la table).

## Gates à construire (mutualisées par famille)

La cible d'une gate suit l'ordre de préférence de l'ADR 0001, avec un niveau
ajouté en tête par l'ADR 0002 :

0. **La loi du firmware**, quand le port en a une : la valeur 0–127 passe par la
   loi VERIFIED du fichier nd-matrix-1. La quantité mesurée sur l'audio (taux,
   fréquence, temps, RT60) doit égaler ce que donnent les mots firmware à ce
   réglage. Une loi EMPIRICAL ou ASSUMED se mesure aussi, mais son écart se
   rapporte comme une incertitude de la cible, pas comme un échec du port.
1. **Spec physique**, sinon (rotary).
2. **Comportement réglé mesuré**, sinon (le taux mesuré égale le taux réglé).

Les familles :

1. **Taux LFO** : existe (`fx_check_phaser.py`, `fx-spike/fx_check.py`).
2. **Réponse en fréquence** (EQ, LP24/HP24, wah, couleur de reverb) : sweep, puis
   courbe de magnitude.
3. **Temps de delay** : autocorrélation de la réponse impulsionnelle.
4. **RT60** (reverb) : décroissance de la réponse impulsionnelle.
5. **Courbe de compression** : niveau d'entrée contre niveau de sortie.
6. **Raies latérales** (ring mod) : FFT, pics à f ± fc.
7. **THD et réponse du cabinet** (amp) : harmoniques sur un sinus, puis réponse
   impulsionnelle du FIR.

Une gate qui compare à une loi firmware vérifie aussi le **taux** : le port rendu
à 48 kHz doit tomber sur la même fréquence que la loi à 43 402,34 Hz. Sans ça, un
décalage de 10 % passe inaperçu.

## Ordre (levier : harnais + gate mutualisés, facile → dur)

- **Batch 0, fait** : rotary (setBfree), phaser (`juce::dsp`).
- **Batch 1** : famille modulation, depuis FW : PHAS (refait), CHOR, VIBE, ENS,
  SPIN, FLANG, TREM, A-PAN. Harnais JUCE et gate taux LFO existants.
- **Batch 2** : famille filtre, depuis FW : EQ (tone stack), LP24/HP24, WAH,
  A-WAH. Construit la gate réponse en fréquence.
- **Batch 3** : delay, depuis FW pour le temps, la sync, le feedback et le mix ;
  GÉN pour analog, ping-pong, filtres et effets de feedback. Construit la gate
  temps de delay.
- **Batch 4** : compresseur, depuis FW. Construit la gate courbe de compression.
- **Batch 5** : RM et PUMP, depuis FW (gates raies latérales et LFO au tempo).
- **Batch 6** : reverb, depuis FW pour SPRING, BOOTH, ROOM, HALL, CATH et STAGE
  variation ; GÉN pour STAGE type 6. Gate RT60. Le cas dur SPRING a désormais une
  source.
- **Batch 7** : amp (TWIN, JC, SMALL et cabinet), depuis FW. Gate THD et cabinet.
  Le cas dur a désormais une source, Guitarix n'est plus nécessaire.

## Avant chaque port

- **Relire le code, pas le doc.** Les tables ci-dessus viennent des docs et des
  en-têtes de fichiers de nd-matrix-1. Plusieurs se contredisent. Lire le fichier
  `fw_*.rs` du bloc, ses tables (`*_data.rs`, `*_dense.rs`, `*_tables.rs`) et son
  test golden avant d'écrire une ligne.
- **Lire la routine d'origine, ici même** (2026-11-25). L'image FX se lit
  désormais en local dans Ghidra, avec l'extension `roblg/ghidra-sharc` et le
  convertisseur de `C:\tools\sharc-fx` : le flux de boot 2157x est déplié,
  puis la L1 est replacée dans l'espace short-word. Les adresses de nd-matrix-1
  y tombent sur du code. Ce sont des adresses du **cœur 2** de l'image FX (cœur 1 =
  cœur 2 + 0x974). Sur le cœur 2, les 25 adresses tombent pile au début d'une
  routine. LP24 et COMP sont des routines du cœur 1. Comparaison des ports avec
  les routines décompilées : `C:\tools\sharc-fx\compare\`. Ni l'image ni le code décompilé n'entrent dans le dépôt : c'est le
  firmware de Clavia.
- **Licence.** nd-matrix-1 est sous PolyForm Noncommercial 1.0.0, et sa notice
  renvoie à `ymatrix1/nord-stage-4-emulator`. Ce projet est personnel et jamais
  distribué, ce qui reste dans l'usage non commercial. Garder la notice dans
  chaque fichier porté. **Si le projet devait un jour être distribué, ces ports
  seraient le premier point à revoir.**
- **Pas d'oracle ici.** Ce projet n'a pas l'émulateur SHARC. La vérification
  d'un port contre le firmware se fait par les lois, les mots et les vecteurs
  golden publiés par nd-matrix-1. Le port hérite donc de leurs incertitudes
  (ASSUMED, EMPIRICAL), et la gate les rapporte.

## Ports de nd-matrix-1 contre le firmware décompilé (2026-11-25)

Comparaison des 24 routines, chacune contre sa décompilation Ghidra sur le cœur 2
de l'image FX (LP24 sur le cœur 1, à 0x124EFA). Rapports détaillés, avec une
preuve par ligne : `C:\tools\sharc-fx\compare\` (mod1.md, mod2.md,
amp_eq_comp_delay.md, reverb.md). Ils restent hors du dépôt, puisqu'ils citent le
firmware.

**Les 24 correspondent au niveau du code, aucune ne diffère.** Seules les valeurs de coefficients de CABINET restent hors de portée du code : ce sont des données, que la mesure oracle de nd-matrix-1 couvre.

| Famille | Résultat |
|---|---|
| Mod 1 : TREM, PUMP, A-PAN, RM, WAH, A-WAH | 6 correspondent. PUMP, RM, WAH et A-WAH instruction pour instruction (50/50, 77/77, 86/86, 84/84). |
| Mod 2 : CHOR, CHOR var, FLANG, PHAS 0, PHAS 1, ENS, VIBE, SPIN | 8 correspondent. SPIN, d'abord jugé partiel sur le décompilé, correspond dans le listing d'instructions : la boucle matérielle lit le second anneau par I7 (`DM(M0,I7)`, `DM(M2,I7)`), charge `DM(0xc2869)`, et stocke `DM(0x24,I3) = S1` après `F1 = F5*F3` avec `F3 = DM(-0x20,I1)`, comme `fw_spin.rs`. Le décompilé avait perdu le corps de boucle et la deuxième voie SIMD. CHOR et FLANG sont confirmés au listing de la même façon, avec une instruction par `m.apply` (139 et 81). CHOR pondère bien ses 4 taps par canal. FLANG interpole un tap par canal, chacun sur son propre LFO, avec les deux poids. Le tap non pondéré du décompilé était, là aussi, un artefact de voie SIMD. CHOR var, PHAS 0, ENS et VIBE sont confirmés au listing par un aligneur qui compare chaque instruction à son `m.apply` (destinations, opération, registres, adresses) et chaque corps de boucle à son `for` : 141, 158, 146 et 126 instructions, aucun écart. L'aligneur détecte un poids, un opérande, un swap ou une base de table mutés. Les quatre points opaques du décompilé sont tranchés en faveur des ports : CHOR var interpole un tap par voie avec deux poids, comme FLANG. Les drapeaux AV et AC de PHAS 0 viennent de la soustraction entière `R1 = R0 - R1` (sw:1237b9), celle sur laquelle le port calcule `fl_add_sub`. ENS sort `(tap1 + tap2 + tap3) * [0xc]` par voie, sans terme dry. VIBE donne à la voie PEy son propre LFO, `mot + [-3]`, par `SWAP R1 <-> S2` (sw:123c9a). |
| Ampli, EQ, comp, delay : COMP, DELAY, DRIVE, TONE, LP24, CABINET | 5 correspondent, COMP et DELAY au niveau de l'instruction. CABINET, d'abord partiel, correspond dans le listing d'instructions : `out = 128 * (FIR(x) + ctx[-0x1e] * banc(x retardé))`, avec un banc de biquads en cascade, branché en parallèle du FIR. Le commentaire du port (« followed by ») est faux, mais sa sortie ne change pas : le port convolue la réponse mesurée. Le test `ASTATX 0x20` est une garde NaN, sans effet sur un signal fini. Les coefficients et le nombre de taps (105, 130 ou 99 selon le type) sont des données. Sa variante CABINET2 (0x122B1D) est la même routine, avec un second tampon ajouté au FIR et sans avance de pointeur : nd-matrix-1 la porte comme callee de la Leslie (`fw_leslie_callee.rs`, 111 instructions sur 111 adresses), et aucun port côté ampli. TONE4 (0x124497, `FwToneStack4`), la version à 4 trames de TONE, correspond aussi dans le listing. Son seul écart est le même que celui de TONE : le lisseur de sortie s'écrit `(u + y*p) - u*p`, là où le port écrit `u + p*(y - u)`. |
| Reverb : spring core et wrap, multi-tap core et wrap | 4 correspondent. Les mots d'instance (35 et 34) et les coefficients Butterworth fs/4 sont égaux aux données de l'image. |

À reprendre au moment de porter, pour coller au firmware au bit près :

- **Ordre des opérations.** Le firmware divise par une estimation de réciproque
  suivie de deux pas de Newton (DELAY, et 1/sqrt dans LP24), là où le port fait
  une division exacte. Ses lisseurs s'écrivent `(s*K + t) - t*K` ou
  `(u + x*a) - u*a`, et pas `t + K*(s - t)`. Le « bit exact » de `fw_eq.rs:2` est
  donc douteux.
- **Comptes de boucle et pointeurs.** Les ports ajoutent un plafond
  `MAX_LOOP = 64` que le firmware n'a pas. Retiré des dix ports Mod 2 le 2026-11-26 (nd-matrix-1 : PHAS 0, ENS
  et VIBE en 7afc25c sur `main` local, les sept autres en 88cceab,
  rien poussé) ; corps de boucle et mot de compte vérifiés
  au listing, sortie inchangée, le compte valant au plus 8 par `process`.
  Le générateur Leslie garde son plafond. TREM et A-PAN ignorent leur mot de
  compte de boucle. A-PAN lit `ctx[-0x1F]` en direct, alors que le firmware passe
  par le pointeur `DM(-0x1b,I1)`. LP24 code ses compteurs en dur.
- **Côté port, pas un défaut.** `fw_rvbm.rs:180-186` initialise d'un coup le
  send lissé `c[-29]`, mais pas le dry `c[-28]`. Écrire aussi `c[-28]` casse les
  deux tests oracle du multi-tap (`e40_port_reproduces_the_oracle_fingerprints`,
  `e40_port_equals_the_oracle_over_the_whole_tail`, empreinte du type 2 dès le
  premier cas) : l'oracle SHARC démarre donc avec le dry non lissé, et le port le
  suit. Correctif retiré. Que le Stage réel fasse de même au changement de type
  reste non vérifié : l'oracle part de l'image, pas d'une capture du matériel.

Angles morts de la décompilation : les boucles matérielles (seul un passage est
visible), la deuxième voie SIMD, les longueurs de tampons circulaires et les
modes d'arrondi. Pour les trancher, il faut le listing d'instructions, pas le C.

## Notes

- L'A/B contre un proxy commercial est peu fiable en headless (ADR 0001) : la
  cible reste la loi firmware, la spec physique ou le comportement réglé, pas une
  référence commerciale.
- Chaque effet passe la même exigence que les spikes : la gate se livre avec son
  chemin d'échec observé, et rend le tableau mesuré, jamais le mot « passe ».
- Le DSP porté rejoint `source/fx/` seulement quand sa gate est verte ; jusque-là
  il vit sous `.scratch/nord-plugin/fx-spike/`.

## PHAS 0 en C++ direct (2026-11-26)

Premier port du lot 1 : `source/fx/phas0.h`, test `fx_phas0` (`tests/fx_phas0_test.cpp`).

- **Forme.** Les opérations de `fw_phas0.rs` dans le même ordre, mais sur des
  `float` locaux. Plus de banc de registres émulé ni de table de régions mémoire.
  L'état reste les mots de contexte du firmware, c[-0x20..0x2A]. Les deux mots
  que l'ARM remplit (c[-31], le mot de phase, et c[26], la table du LFO) sont
  deux pointeurs passés à `process`.
- **Conformité.** 0 mot hors tolérance contre les vecteurs golden de nd-matrix-1,
  importés par `tools/fx_golden_import.py` dans `tests/golden/phas0_golden.h` :
  trois appels, contexte final compris, tolérance 5e-6 comme leur port Rust. Le
  banc donne la même somme de contrôle de sortie que le port Rust (-595.017).
- **Chemin d'échec observé.** Coefficient 0,85 changé en 0,86 : 44 mots faux.
  Moyenne /2 changée en /2,01 : 26 mots faux. Branche AC ou AV inversée : 54 mots
  faux. **Angle mort** : `at >= elapsed` changé en `>` passe, car le golden ne
  touche jamais l'égalité.
- **Coût.** Même protocole que la mesure Rust (contexte golden, sinus, 8 frames
  par appel, 43 402 frames/s) : **34,7 ns/frame contre 486 ns émulé, soit 14×**,
  0,15 % d'un cœur. Le sinus d'entrée est compté dans les deux mesures.
- **Pas encore fait.** Les lois 0–127 (`fw_mod2_law_stage.rs` : ligne
  d'instance, mots de type, lois joint et dense, `PHAS_TABLE`), le taux de
  l'hôte, et l'intégration dans le `Rack`.

## Lois PHAS 0 et Rack (2026-11-26)

- **`source/fx/mod2.h`, l'unité MOD 2.** Elle porte les lois 0–127 de
  `fw_mod2_law_stage.rs` pour le type 0 : ligne d'instance, mots de type, lois
  amount et rate à 44 nœuds, loi jointe `c[-28]`, table LFO. Les tables sont
  importées par `tools/fx_tables_import.py` dans `source/fx/phas0_tables.h`.
  L'unité prend aussi le taux de l'hôte, en rééchelonnant l'incrément de phase
  par F/fs comme nd-matrix-1, et fait des appels de 4 frames, soit 4 frames de
  latence. Les autres types laissent passer le signal.
- **Contre `FwLawStage`.** Référence `tests/golden/phas0_stage.h`, dumpée une
  fois depuis nd-matrix-1, sur 4 réglages et 3 taux d'hôte (44,1, 48 et 96 kHz).
  Le contexte après les lois est identique mot pour mot, et la sortie identique
  au bit sur 2 048 frames (écart maximal 0). Mutants attrapés : incrément de
  phase non rééchelonné, nœud décalé, loi jointe /128, loi amount lue au rate.
- **`source/fx/rack.h`, le `Rack`.** `prepare`, `set(layer, LayerFx)` et
  `process(layers, out)`, une chaîne par layer (PIANO, SYNTH) qui ne contient
  que MOD 2. Le test vérifie qu'un layer avec l'unité active égale l'unité
  seule, qu'un layer avec l'unité éteinte passe tel quel, que les deux
  s'additionnent, et que le réarmement part du silence (mutant attrapé).
- **Pas branché au plugin.** Aucun paramètre n'atteint MOD 2 : les paramètres
  hôte sont générés depuis les commandes du panneau, et la section LAYER
  EFFECTS n'en a aucune.

## Branchement, review et simplify (2026-11-26)

- **Branché, MOD 2 éteint** (choix de l'utilisateur). PIANO est rendu dans la
  layer 0 du `Rack` et SYNTH dans la layer 1. Le `Rack` possède ces tampons :
  `prepare(rate, maxFrames)`, `layer(i)`, `process(out, frames)`. Il fait la
  somme dans la sortie et ne vide que les frames utilisées. Le son ne change
  pas, et la suite complète passe (10/10).
- **Review et simplify appliqués.**
  - `Mod2::set(on, type, rate, amount)` : le marqueur de type -1 qui voulait
    dire « éteint » est remplacé par un booléen ON.
  - La loi jointe est écrite en dernier, donc sans filtrage. Le code mort a
    été retiré.
  - La règle de comparaison golden est partagée (`tests/golden/compare.h`),
    l'origine du contexte s'appelle `Phas0::kOrigin`, et le DAZ du test est
    portable.
  - La source du dump Rust est conservée dans `tools/ndm1_phas0_stage_dump.rs`.
  - Le banc tourne maintenant à 4 frames par appel avec l'entrée calculée hors
    chrono : **36,6 ns/frame**, sortie toujours identique au bit.
- **Différé, à décider.**
  - Une cadence de 4 frames possédée par le `Rack`, avec une latence constante
    déclarée à l'hôte. Aujourd'hui chaque unité a sa file, et activer MOD 2
    décale le layer de 4 frames.
  - `set(ProgramFx)` pour GLOBAL, GROUP et le Rotary.
  - Un `firmware_law.h` commun dès qu'une deuxième unité firmware arrive.

## Latence fixe (2026-11-26)

- **Une seule cadence, dans le `Rack`.** `kBlock` vaut 4. Chaque unité doit
  avoir une taille d'appel qui divise 4, ce que vérifie un `static_assert` (les
  routines du firmware tournent par 2 ou 4 frames). Le `Rack` rassemble 4 frames
  de chaque layer, passe chaque chaîne une fois sur le bloc, et rend la somme
  4 frames plus tard. `Mod2` n'a plus de file à lui : `processBlock`.
- **Latence constante de 4 frames**, que des unités soient actives ou non,
  déclarée à l'hôte dès la construction (`setLatencySamples`). Activer une
  unité ne décale plus son layer dans le temps.
- **Bloc perdu** (lock non obtenu, rien de chargé) : le `Rack` avance quand
  même sur du silence, et les frames en vol ne ressortent pas après le trou.
- Sortie toujours identique au bit à `FwLawStage`. Mutants attrapés : mix lu
  après le calcul du bloc, écriture avant lecture, chaîne sautée, layer non
  vidée, pas de redémarrage au réarmement.

## PHAS 1, et MOD 2 générique (2026-11-27)

- **`source/fx/phas1.h`**, routine 0x1238FC (kFx2Type 1, variation de PHAS) en
  C++ direct depuis `fw_phas1.rs`. 0 mot hors tolérance contre le golden PHAS1
  de nd-matrix-1. **21,7 ns/frame** après simplify (PHAS 0 : 33,8). Fait du firmware gardé tel
  quel : la routine échange les voies par r7 et range la forme gauche dans les
  deux mots c[-28] et c[-27], donc la voie droite tourne sur la forme gauche.
- **Helpers SHARC communs** dans `source/fx/sharc.h` : le contexte, RECIPS,
  la division Newton, CLIP. Les routines sont des fonctions libres sur un
  pointeur c[0]. `Mod2` possède le seul contexte et choisit la routine selon
  le type.
- **Lois par type.** `tools/fx_tables_import.py` sort maintenant
  `source/fx/mod2_tables.h` (`kTypes[]`, indexé par kFx2Type) : ligne
  d'instance telle que `FwLawStage::build` la laisse (pointeurs relogés,
  mots de `fix_pointers` posés), mots de type, lois, loi jointe, et
  incréments de phase à rééchelonner. Le contexte se compare donc mot pour mot,
  sans mots sautés.
- **Renommages.** `fx_phas0` devient `fx_routines` (`tests/fx_routines_test.cpp`).
  `phas0_tables.h` devient `mod2_tables.h`, `phas0_stage.h` devient
  `mod2_stage.h`, et `ndm1_phas0_stage_dump.rs` devient `ndm1_mod2_stage_dump.rs`
  (types 0 et 1).
- **Contre `FwLawStage`.** Types 0 et 1, 4 réglages, 3 taux d'hôte : contexte
  identique, sortie identique au bit.
- **Mutants.** Les 7 sont attrapés : voies non échangées, choix de forme
  inversé, feedback par voie, mix sans feedback, sans clip, mauvais pointeur de
  phase, pas de rééchelonnement. **Angle mort** du dump de stage : les trois
  premiers passent ce test, car la ligne d'instance démarre avec des voies
  égales et un feedback nul. Seul le golden de la routine les voit.
- **Review et simplify.** Constantes d'adresse émises par l'importeur au lieu d'être retapées dans le test. L'importeur refuse maintenant des types non contigus et un mot écrit par deux lois sans loi jointe (FLANG c[-16] tombera dessus). Dans PHAS 1 : la voie droite morte de la forme est retirée, p, q2 et le gain sont calculés une fois par appel, et le feedback reste en local entre les frames. Sortie toujours identique au bit.
- **Différé à FLANG.** Résoudre les pointeurs de routine depuis les mots relogés, avec une carte mémoire contexte + anneaux dans Mod2, au lieu du switch. Ajouter un id de routine par entrée de kTypes (les types 2/3, 8/9 et 10/11 partagent une routine).
- **Reste.** FLANG (anneau, délais rééchelonnés en fs/F, loi
  `A(amt) R(rate) / R(64)`), ENS, SPIN, puis CHOR et VIBE, qui ont leurs
  propres stages chez nd-matrix-1.

## FLANG (2026-11-27)

- **FLANG en C++** (`source/fx/flang.h`, types 2 et 3, routine 0x12348D),
  porté à la main depuis `fw_flang.rs`. 0 mot hors tolérance contre le golden
  FLANG au premier passage, à 1e-4 (le LOOSE de nd-matrix-1 : f32 contre les
  registres 40 bits du firmware, à travers le feedback). Mots du ring changés
  comparés aussi, offsets exacts. **6,4 ns/frame.**
- **Mod2** : ring possédé par l'unité, pointeurs résolus depuis les mots
  relogés (`at()`), routine choisie par `kTypes[type].routine`. Loi produit
  `A(amt) R(rate) / R(64)` pour un mot écrit par deux lois sans loi jointe,
  puis c[-15] = -100 - c[-16], puis délais rééchelonnés en fs/F.
- **Importeur** : TYPES en dicts nommés. Variation 3 reçoit d'abord les mots
  du type 2. La garde « mot écrit par deux lois » revient : loi jointe, ou mot
  listé en `product` ; vérifiée sur une entrée fausse (sortie 1).
- **Contre `FwLawStage`.** Types 0 à 3, 4 réglages, 3 taux : contexte identique,
  sortie identique au bit.
- **Review.** Trouvaille importante : à 176,4/192 kHz, délais rééchelonnés
  dépassent le ring firmware de 512 frames, et lecture sort du tableau. Ring
  maintenant de 512 × ceil(fs/F) frames (jusqu'à 384 kHz). Nouveau test : premier
  écho d'une impulsion au même temps à 48 et 192 kHz, à 2 frames près. Écart
  de 37 µs résiduel : routine écrit avant de lire, une frame par passage qui
  ne se met pas à l'échelle. Ring à longueur firmware plante ce test.
- **Mutants**, tous attrapés par au moins un test : voies non choisies par
  c[-3], tap droit sur mots pairs, pas de wrap arrière, sans feedback, gain non
  lissé, sans règle du centre, délais non rééchelonnés, loi produit sans R(64).
  Golden de routine ne voit ni wrap arrière ni lois ; test de stage les voit.
- **Simplify.** Appliqué : ring zéroté sur sa longueur utile, `rest` hissé,
  ring_diff parsé par `words()`, TYPES en dicts. Sauté : résolveur d'adresse
  partagé avec le test (le test reste oracle indépendant ; à revoir avec ENS
  et son second ring), cache de R(64), ternaire `r64 != 0` (copie de
  nd-matrix-1), facteur de ring plus serré (borne de 170 frames non dérivée).
- **Reste.** ENS (second ring à +0x202, table), SPIN, puis CHOR et VIBE. Types
  4 à 7 font un trou dans `kTypes` : à régler avec ENS.
## ENS (2026-11-27)

- **ENS en C++** (`source/fx/ens.h`, types 8 et 9, routine 0x123A7B), porté à
  la main depuis `fw_ens.rs`. 0 mot hors tolérance (1e-4) contre golden ENS au
  premier passage, ring compris. **11,6 ns/frame** après simplify.
- Routine : table d'onde de 1025 mots (`kEnsTable`, importée), deux rings de
  0x200 mots (droite à c[-32], gauche à +0x202) et leur paire de garde, trois
  taps par voie interpolés entre deux frames, sortie mouillée seule fois gain
  lissé. Faits du firmware gardés : fraction de phase droite pour toutes les
  LFO ; dans variation (c[16] = 0), deux voies d'un tap prennent délai gauche.
- **Mod2** : types 4 à 7 sont des entrées `Routine::None` (importeur remplit
  les trous), qui laissent passer le signal comme unité éteinte ; testé sur
  table, pas sur liste en dur.
- **Contre `FwLawStage`.** Types 0 à 3, 8, 9 ; 4 réglages ; 3 taux : contexte
  identique, sortie identique au bit (24 lignes).
- **Mutants**, tous attrapés par au moins un test : variation ignorée (stage
  seul), fraction gauche (golden seul : ligne d'instance donne même fraction
  aux deux phases), sans garde, tap 3 sur première LFO, sans wrap arrière, gain
  non lissé, ring gauche nourri par droite.
- **Review.** Commentaires corrigés (décalage c[-4] = 300°, pas quart de
  tour). **À trancher** : ENS ne rééchelonne aucun délai, comme nd-matrix-1 ;
  à 96 kHz ses délais durent moitié moins en secondes. Gardé pour parité.
- **Simplify.** `sharc::Ring` partagé par FLANG et ENS (post-modify circulaire),
  `phaseMagnitude` réutilisé, lissage en lambda, trois taps en une boucle sur
  c[-26 + 6t], ring zéroté en entier (plus de couplage à taille ENS). Sauté :
  garde copiée seulement quand utile, masque puissance de 2 au lieu du wrap,
  liste de tables dans importeur.
- **Reste.** SPIN (types 10, 11 ; second ring 0xB5000, mots scratch), puis CHOR
  et VIBE.
## SPIN (2026-11-27)

- **SPIN en C++** (`source/fx/spin.h`, types 10 et 11, routine 0x123557), porté
  à la main depuis `fw_spin.rs`. Golden à 1e-4 : 0 mot hors tolérance, ring et
  second ring compris, après une correction : phase lue avant lissages (golden
  pointe c[-8] sur c[-19], que routine lisse ensuite). **24,8 ns/frame.**
- Routine : vitesse de rotor en rampe bornée, position lissée par polynôme
  impair, trois taps sur ring court (0xC8 mots par moitié, paires de garde),
  écho stéréo sur second ring (0x26C mots, à 0xB5000) croisé entre voies, deux
  sections un-pôle, gain de sortie. Mots scratch du firmware (DM 0xC2861..)
  toujours écrits avant lecture dans un appel : locaux.
- **Mod2** : second ring dans même mémoire (`kRing2Address`), bornes nommées
  (`kSpinMemoryWords`, `kSpinEchoMemoryWords`) et vérifiées à la compilation.
  Importeur reloge c[27..29] par `fix`. Golden importeur sort `ring2_diff` ;
  test de routines vérifie les deux rings pour chaque routine.
- **Contre `FwLawStage`.** Types 0–3, 8–11 ; 4 réglages ; 3 taux : 32 lignes,
  contexte et sortie identiques au bit.
- **Mutants**, tous attrapés par au moins un test : offset droit perdu, vitesse
  non bornée (stage seul), feedback non croisé (golden seul), sans garde, tap 3
  non miroir, écho non croisé, section sans zéro, écho non amorti. Angles morts
  notés dans `fx_mod2_test.cpp`.
- **Review.** `near`/`far` renommés (macros vides de windef.h), `floor` renommé.
  **À trancher** : SPIN ne rééchelonne rien, comme nd-matrix-1 ; à 96 kHz,
  rotor tourne et accélère environ 2,2× plus vite en Hz. Gardé pour parité.
- **Simplify.** `sharc::kSmoothing` / `smooth()` partagés (FLANG, SPIN),
  `Ring::guardPairs` (ENS, SPIN), état SPIN en locaux entre blocs (coût
  inchangé, mesuré 3 fois), relocation du second ring par `fix`. Sauté : copie
  de l'entrée `fr` (évite alias avec écritures de sortie), polynôme impair
  partagé avec PHAS 1, lecture de tap partagée avec ENS.
- **Reste.** CHOR et VIBE, stages séparés chez nd-matrix-1.
## VIBE (2026-11-27)

- **VIBE en C++** (`source/fx/vibe.h`, types 6 et 7, routine 0x123C84), porté
  depuis `fw_vibe.rs`, avec lois de `fw_vibe_stage.rs` (formes closes :
  profondeur v/128, incrément 0x3200 + 512 floor(v²/4)). Golden à 1e-4 :
  0 mot hors tolérance au premier passage. **21 ns/frame** après simplify.
- Routine : parabole clippée, trois passe-tout par voie, ring stéréo de 0x400
  mots lu au tap −600 mots, deux sections par chemin (mouillé, sec).
- **nd-matrix-1 lit hors de son ring dès 96 kHz** : son stage rééchelonne le tap
  (−1328 mots à 96 kHz) sans agrandir le ring de 0x400. Mod2 garde ring
  firmware tant que tap et ses deux paires lues après tiennent (parité, y
  compris lecture au-delà de la fin sur mots jamais écrits), et l'agrandit
  au-delà (`vibeRingWords`). Test de stage : sortie VIBE non comparée à 96 kHz
  (contexte oui) ; `checkVibeEcho` tient tap à son temps, 6,9 ms, à 48 et
  192 kHz (3 frames près : passe-tout et sections tournent par frame d'hôte).
- **Contre stages nd-matrix-1** : 41 cas dont cas long VIBE (8192 frames, taux
  127) ajouté pour atteindre clip de parabole ; 39 identiques au bit, 2 non
  comparés exprès.
- **Mutants** attrapés par au moins un test : sans clip (cas long seul), deux
  passe-tout au lieu de trois, signe d'une section, chemin sec C perdu, loi de
  profondeur inversée (stage seul), ring firmware partout (plante). Mutant
  « voie droite sur phase droite » équivalent : routine écrit c[-24] = c[-25]
  juste avant de lire.
- **Simplify.** Passe-tout partagé PHAS 1 / VIBE (`sharc::allpass<Clipped>`),
  états VIBE en locaux (23,5 → 21 ns), règle du ring nommée une fois, `Mod2::kVibe`.
  Sauté : parse de ligne VIBE par `pairs` (syntaxe Rust différente), incrément
  VIBE par boucle générique de phase.
- **Reste.** CHOR (types 4, 5 ; deux routines, stage `fw_mod2.rs`).
## CHOR (2026-11-27) : MOD 2 complet

- **CHOR en C++** (`source/fx/chorus.h`, type 4 soft 0x122E24, type 5
  variation 0x122F77), portés depuis `fw_chorus4.rs`, `fw_chorus5.rs`, avec
  lois et ligne d'instance de `fw_mod2.rs` (code chez nd-matrix-1, donc écrites
  dans chorus.h ; dump de stage vérifie chaque mot). Goldens CH4/CH5 à
  tolérances de nd-matrix-1 (5e-6, contexte 2e-5) : 0 mot hors tolérance au
  premier passage. **11,5 / 13,5 ns/frame.**
- Soft : LFO triangle ou polynôme impair (c[11]), délais et mix lissés, deux
  taps par voie, feedback par voie, sec × c[2]. Variation : |p| lissé, un tap,
  quatre sections comme VIBE, sec × c[-5].
- **Tous les kFx2Type 0–11 branchés.** Stage dump : 49 cas, 47 identiques au
  bit, 2 VIBE 96 kHz non comparés exprès. Type hors table laisse passer signal.
- **Mutants** attrapés par au moins un test : c[11] ignoré (stage seul),
  feedback absent (golden seul), mix inversés, second lissage sur c[-8] neuf
  (golden seul), phase non lissée, section C perdue, délais non bornés (stage
  seul). Équivalents : c[-4] non réglé (c[-6] = c[-4] = 0). **Angle mort** :
  branche c[10] = 0 de soft jamais exercée (golden et stage ont c[10] ≠ 0).
- **À trancher** : délais CHOR bornés à 250 frames, comme nd-matrix-1 ; dès
  96 kHz chorus raccourcit (2,6 ms au lieu de 4,1). Même famille qu'ENS et
  SPIN.
- **Simplify.** Partagés dans `sharc.h` : `section<>` (VIBE, CHOR var),
  `HalfTap` et `writeHalves` (ENS, SPIN, CHOR), `oddPoly` (PHAS 1, SPIN, CHOR),
  `smooth(s, t, k)`. Lois VIBE dans `vibe.h` (`vibeLaws`, `vibeBase`), un seul
  `switch` par étape dans Mod2. `near` revenu dans SPIN renommé. Sauté : garde
  copiée seulement quand utile, fonctions soft/variation séparées.
- **Reste du ticket.** Rien côté MOD 2. Décisions ouvertes : taux d'hôte pour
  ENS, SPIN, CHOR ; CLAUDE.md « pas de DSP ».
## Décision : taux d'hôte (2026-11-27)

**Parité avec nd-matrix-1 gardée**, tranché par l'utilisateur. ENS (délais),
SPIN (vitesse et rampe du rotor) et CHOR (délais bornés à 250 frames) gardent
le comportement de nd-matrix-1 au-dessus de 48 kHz, même si leurs durées en
secondes changent alors. Seul écart voulu : VIBE et FLANG agrandissent leur
ring là où nd-matrix-1 lirait hors du sien (aucune lecture hors tableau en
C++), avec résultat identique tant que le ring firmware suffit.
## MOD 1 : TREM, routine (2026-11-28)

Ordre tranché par l'utilisateur : **porter les six types de MOD 1 d'abord**,
câbler le panneau ensuite, comme MOD 2.

- **TREM** (`source/fx/trem.h`) : routine 0x122C39 depuis `fw_allpass.rs`,
  mêmes opérations dans le même ordre. LFO en double comme le modèle.
- **Golden `AP`** importé dans `tests/golden/trem_golden.h`. Pas de ring ; le
  compteur que lit le pointeur de passe c[-29] arrive par appel dans `extra`
  (l'importeur sait maintenant lire un golden sans ring et avec `EXTRA`).
- **Vérifié** : 3 appels et contexte final dans la tolérance 5e-6. Check
  calibré : `+ aR` remplacé par `+ aL` donne 24 mots faux, puis 0 restauré.
- **Reste pour TREM** : l'étage (mots d'install, lois `kFx1Amt` et rate,
  `fw_mod1.rs`) vient avec l'unité MOD 1, quand A-PAN la partagera.

## MOD 1 : A-PAN, routine (2026-11-28)

- **A-PAN** (`source/fx/apan.h`) : routine 0x122D93 depuis `fw_autopan.rs`,
  mêmes opérations dans le même ordre. Trois lissages (A, P, B) écrits en
  paires, LFO de la phase gauche en double, gains `P ± w` par frame.
- **Golden `PAN`** importé dans `tests/golden/apan_golden.h`. Pas de ring ; le
  pointeur de passe c[-27] vise la phase du contexte lui-même, donc rien
  d'extérieur à lire.
- **Vérifié** : 3 appels et contexte final à 5e-6. Check calibré : `p - w`
  remplacé par `p + w` donne 12 mots faux, puis 0 restauré.
- **Reste** : l'étage commun TREM / A-PAN (`fw_mod1.rs` : mots d'install,
  lois depth et rate, échelle de taux d'hôte), avec l'unité MOD 1.

## MOD 1 : RM, routine (2026-11-28)

- **RM** (`source/fx/rm.h`) : routine 0x1239D0 depuis le port instruction par
  instruction `fw_rm.rs`, lu registre par registre. Golden `RM` à 5e-6.
- **Checks calibrés** : signe de la profondeur (16 mots), pas d'avance de
  phase (18), pas de décalage du canal droit (8).

## MOD 1 : WAH, routine (2026-11-28)

- **WAH** (`source/fx/wah.h`, kFx1Type 8, 9) : routine 0x123DD2 depuis
  `fw_wah.rs`. LFO ou position fixe c[-16] (c[3] = 0, le mode PED), lissage
  du balayage, filtre à variables d'état sur 2x, mélange par c[1]. Golden
  `WAH` à 5e-6.
- **Checks calibrés** : signe du mélange (24 mots), LFO et position fixe
  échangés (30), signe de l'intégrateur (28).

## MOD 1 : A-WAH, routine (2026-11-28)

- **A-WAH** (`source/fx/awah.h`, kFx1Type 6, 7) : routine 0x123E9B depuis
  `fw_awah.rs`. Énergie de l'appel précédent, enveloppe attaque / relâche,
  seuil, lissage du balayage ; même section résonante que WAH, désormais
  partagée (`wahSection` dans `wah.h`). Golden `AWAH` à 5e-6, WAH toujours vert.
- **Checks calibrés** : attaque et relâche échangées (32 mots), somme
  d'énergie retirée (26).
- **Angle mort** : le plancher à 0 du seuil n'est jamais atteint par le
  golden (le retirer passe encore).

## MOD 1 : PUMP, routine (2026-11-28) — six routines portées

- **PUMP** (`source/fx/pump.h`, kFx1Type 10, 11) : routine 0x122D2C depuis
  `fw_pump.rs`. Phase saturée à c[-22], redémarrage en bas quand le mot de
  déclenchement change, rampe du mot pointé par c[-29] (phase ou Master
  Clock), mélange x / x², lissage, un gain par voie. Golden `PUMP` à 5e-6.
- **Checks calibrés** : plafond retiré (28 mots), signe du lissage (18),
  signe du mélange (24).
- **Angle mort du golden comblé** : il ne redéclenche jamais (c[-21] =
  c[-20]). `checkPumpRetrigger` construit le cas ; retirer le redémarrage ou
  la recopie du mot le fait échouer. Il tient la lecture du modèle de
  nd-matrix-1, pas l'oracle.
- **Les six routines MOD 1 sont portées** : TREM, A-PAN, RM, WAH, A-WAH,
  PUMP. Suite : l'unité MOD 1 (mots d'install et lois rate / amount par
  type, `fw_mod1.rs`, `fw_mod1_rest.rs`, `fw_mod1_data.rs`), puis le panneau.

## MOD 1 : l'unité et le rack (2026-11-28)

- **`Mod1`** (`source/fx/mod1.h`) : `prepare` / `set` / `processBlock`, comme
  `Mod2`. A-PAN et TREM construisent leurs mots et lois fermées en code
  (`fw_mod1.rs`) ; RM, A-WAH, WAH, PUMP lisent `mod1_tables.h` (rangée, mots de
  type, lois à 11 échantillons, 44 nœuds pour les mots de taux de RM et
  A-WAH), généré par `tools/fx_mod1_tables_import.py`. Ces quatre-là tournent
  sur deux frames par appel, comme l'unité piano : deux appels par bloc du rack.
  Incréments de phase au taux d'hôte.
- **Parité** : `tests/golden/mod1_stage.h`, dump des stages nd-matrix-1 pour les
  12 types × 4 réglages × 3 taux (`tools/ndm1_mod1_stage_dump.rs`, nd-matrix-1
  laissé propre). `fx_mod1_test` : 48 contextes au mot près, toutes les sorties
  au bit près. Cinq mutations échouent (loi dense, rééchelle du taux, mot de
  variation TREM, settle, un appel par bloc).
- **Rack** : chaîne par couche MOD 1 puis MOD 2. Inverser l'ordre fait échouer
  1011 échantillons sur 1016.
- **Non câblé** : synchro Master Clock (PUMP et autres types LFO).

## MOD 1 : panneau (2026-11-28) — MOD 1 complet

- **Panneau** : MOD 1 composé comme MOD 2 depuis une table `TYPE_MARKS`
  (`compose_panel.py`) : RATE, AMOUNT, six flèches (A-PAN, TREM, RM à gauche,
  A-WAH, WAH, PUMP à droite, ordre kFx1Type / 2), TYPE, VARIATION sur son mot
  imprimé, ON. `FOCUSED = ('mod1', 'mod2')` : paramètres `piano.mod1.*` et
  `synth.mod1.*`, édités selon FX FOCUS. Le processeur règle les deux unités
  des deux couches à chaque bloc.
- **Mesure** : fenêtres MOD 1 dans `effects_holes.py`. Un knob se mesure
  désormais à son corps seul : les chiffres du cadran tombaient dans les
  fenêtres de MOD 2 (64 × 62 px d'art au lieu de 60 × 60, centre décalé
  jusqu'à 4 px). MOD 1 est à 155 px exactement au-dessus de MOD 2.
- **Vérifié** : `panel_audio_test`, TREM de SYNTH change le sample de 0,041,
  celui de PIANO de rien. Gate : `layout_check` PASS (son trou SYNTH existait
  avant), `painter_check` plat et `--table` PASS, `emit_layout --check`.
- **Non câblé** : SENS (le libellé de RATE pour A-WAH, même paramètre), MST CLK,
  PED au-delà de VARIATION (PED = la variation de WAH et PUMP, types 9 et 11).

## AMP SIM/EQ (2026-11-29) — routines, unité, panneau

- **Routines** (7761ad2) : drive 0x1228CF (`amp_drive.h`), cabinet 0x122A1D en
  réponse impulsionnelle de 400 taps (`cabinet.h`), tone stack 0x1243F4
  (`tone_stack.h`), LP24 / HP24 0x124EFA (`lp24.h`). Tables et goldens importés
  par `tools/fx_amp_tables_import.py` et `tools/fx_amp_golden_import.py`. Écart
  au golden : drive Twin 1,4e-6 du pic, JC 1,7e-4, drive + cabinet 9e-4, EQ
  2e-6, LP24 7,2e-7 ; cabinet identique au bit à `FwCabinet`. Chaque check
  rejoué avec un mot perturbé, qui doit échouer.
- **Unité** `fx::Amp` (`amp.h`) : chaîne de `amp_eq.rs`, drive + cabinet si un
  modèle est choisi, puis LP24 / HP24 (cutoff = FREQ, résonance = GAIN, mid de
  l'EQ neutre), puis EQ. Identique au mot près, sur 10 réglages, aux stages de
  nd-matrix-1 sans leur tampon (`tools/ndm1_amp_dump.rs`). Après MOD 2 dans le
  rack, sans latence propre.
- **Panneau** : DRIVE, FREQ, BASS, GAIN, TREBLE, les cinq flèches (SMALL, JC,
  TWIN, LP FILTER, HP FILTER), TYPE, VARIATION et ON sur l'art, mesurés par
  `effects_holes.py`. La liste peut être éteinte (aucun modèle). TO ROTARY n'est
  pas jouée (pas de Rotary) : l'art l'imprime allumée, une lampe que rien
  n'allume la dessine éteinte. BASS / GAIN / TREBLE : milieu = 0 dB, comptes
  -60..60 de 0,25 dB (ASSUMED chez nd-matrix-1).
- **Vérifié** : `panel_audio_test`, TWIN de SYNTH change le sample de 0,22, celui
  de PIANO de rien ; check calibré (unité neutralisée : 0, échec). Gate :
  `layout_check` PASS (trou SYNTH d'avant), `painter_check` plat et `--table`
  PASS, `emit_layout --check`. Suites 13/13 et 10/10.
- **Murs et non faits** :
  - DRIVE sans modèle ne fait rien : le firmware n'installe aucun mot de drive
    pour le type 0, et le tanh de nd-matrix-1 n'est pas du firmware.
    **Faux, corrigé le 2026-12-15 (ticket 23)** : le type 0, LP24 et HP24 installent
    l'overdrive à lampe 0x12500A, porté dans `source/fx/tube_drive.h`.
  - Taux : mots à 43 402,34 Hz joués au taux hôte, coins et centres 1,106 fois
    plus hauts à 48 kHz. nd-matrix-1 corrige l'ampli par RateMatch (défaut
    depuis D180, écart mesuré jusqu'à 3-7 dB par tiers d'octave sur les
    cabinets) ; non porté, à décider pour tout le rack.
  - Lampe Drive (ON au-dessus de DRIVE) : imprimée allumée, non câblée.
  - Morph de DRIVE et FREQ, TO ROTARY.

## RateMatch : tout le rack au taux firmware (2026-11-29)

- **Fait** (1b2e091) : `rate_match.h` porte RateMatch de nd-matrix-1, identique
  au mot sur 44,1, 48 et 96 kHz. Chaque couche du rack passe par lui, ses
  unités tournent à F = 43 402,34 Hz : le décalage de 1,106 noté plus haut
  (AMP, filtres de MOD 1 / MOD 2) disparaît de 44 à environ 700 kHz (anneau de
  512 frames au lieu de 128, stockage seul). Sous 44 kHz, les chaînes restent
  au taux hôte.
- **Coût** : latence de 40 frames à 48 kHz (déclarée à l'hôte) au lieu de 4,
  son sec de chaque couche limité à F / 2 = 21,7 kHz, comme sur le matériel.
- **Vérifié** : rack au bit près contre RateMatch autour du bloc, unités
  éteintes et MOD 2 allumé ; impulsion à `latencyFrames()` ; chaque check
  calibré. Suites 14/14 et 11/11.
- **Revue** : `/code-review` (5 constats mineurs, corrigés) et `/simplify`
  sur AMP et RateMatch (d8af400). Écartés : saut des couches muettes,
  en-tête de test partagé, module commun des importeurs Rust, et assombrir
  l'art plutôt qu'une lampe éteinte pour TO ROTARY.

## DELAY et COMP (2026-11-29) — portés et branchés

- **DELAY** (b153d76, 02da7f0, d552280, 91ec440) : la ligne du firmware n'est pas
  décodée (0x1206B0 porté mais jamais branché chez nd-matrix-1, 0x120AB5 sans
  port). Décision de l'utilisateur : lois firmware VERIFIED (temps
  `kDlyRateClkDiv` sur 14 bits, mix send/dry, feedback v/127) sur la ligne
  moteur de nd-matrix-1, avec ping-pong, filtres HP/LP/BP, ANALOG et effets
  CHOR/VIBE/ENS/FLAM/SPACE, tous ASSUMED (moteur, pas firmware) : exception
  explicite à la règle. `fx_delay` identique au mot aux runs Rust à F, lois
  de temps et de sync au mot sur toutes les valeurs. Synchro tempo (MST CLK)
  portée (`syncWord`) mais non câblée. Pas d'effacement d'1 Mo sur le thread
  audio à l'allumage : compteur d'échantillons écrits.
- **COMP** (9931e46, 2c547de) : routine 0x120630 au mot près, mots de loi du
  firmware (`compressor_row`). FAST : le firmware ignore kCmpResponse, le
  paramètre est stocké et sans effet. Écart de nd-matrix-1 gardé : baisser
  AMOUNT allumé ne réécrit pas le seuil droit c[-0x18] (ce qui l'écrit sur
  le matériel n'est pas capturé).
- **Chaîne** : MOD 1, MOD 2, AMP SIM/EQ, COMP, DELAY (COMP après l'ampli comme
  chez nd-matrix-1 ; position face au DELAY non confirmée par le manuel).
- **Panneau** (d921f42) : DELAY et COMP posés sur l'art, édités selon FX
  FOCUS. Trois lampes pour cinq effets et deux pour trois filtres : un nom
  entre deux lampes les allume toutes les deux (`compose_panel.BETWEEN`,
  `lampShows`). TAP/SET, MST CLK, GLOBAL et ACTIVE dessinées éteintes.
- **Vérifié** : `panel_audio_test`, DELAY de SYNTH 0,055, COMP 0,097, PIANO
  rien ; checks calibrés. Gate vert ; suites 16/16 et 13/13. `/code-review`
  et `/simplify` passés.
- **Reste** : REVERB ; TAP/SET, MST CLK, GLOBAL ; mètre ACTIVE ; assombrir
  l'art à la source plutôt que des lampes éteintes ; câblage des paramètres
  généré depuis la table plutôt qu'écrit à la main par unité.

## REVERB (2026-11-29) — porté et branché, LAYER EFFECTS complet

- **Routines** (df0af33, afdfca4) : SPRING (wrapper 0x12417E, cœur 0x123F61)
  et les multi-taps BOOTH, ROOM, STAGE CHORALE, HALL, CATH (wrapper
  0x120FDB, cœur 0x120D8A), traduits instruction pour instruction des étapes
  générées de nd-matrix-1, tenus à ses vecteurs d'oracle et identiques au mot
  à ses stages sur 8 scénarios. Couleurs DARK / BRIGHT des multi-taps : mots
  VERIFIED, son sans passage oracle.
- **Murs** : STAGE sans CHORALE (kRvbType 6) sans capture, passe à sec
  (décision D91 de nd-matrix-1 contre une construction) ; couleurs du SPRING
  capturées mais jamais portées. Écrit dans `docs/effects-spec.md`.
- **Gardé de nd-matrix-1** : sur les multi-taps, le sec remonte depuis zéro
  après allumage et changement de type (moitié en 7 ms), mot c[-28] non
  réglé ; corrigeable d'une ligne au prix de la parité avec le dump Rust.
- **Panneau** (ce commit) : DRY WET, six types, BRIGHT / DARK, VAR | CHORALE,
  ON. Toute la section LAYER EFFECTS est maintenant jouée.
- **Vérifié** : HALL de SYNTH 0,055, PIANO rien ; check calibré ; gate vert ;
  suites 17/17 et 14/14.
- **Reste** : décision sur STAGE sans CHORALE ; couche muette encore calculée
  et mémoire des deux routines allouée par unité (`/simplify`, écartés) ;
  GLOBAL, TAP/SET, MST CLK.

## Clôture (2026-12-10)

Relu contre le code de master (7e71e10). Toute la section LAYER EFFECTS est
portée et jouée. Depuis la section REVERB : GLOBAL est câblé (DELAY, COMP,
REVERB ; importé des programmes Stage), STAGE sans CHORALE joue (analog-port
ticket 22, choix A de l'utilisateur), les couleurs aussi (ticket 23), et chaque
couche SYNTH a sa propre chaîne (ticket 21). Le ticket est fermé.

Restes, aucun bloquant :

- MST CLK : synchro tempo de PUMP, du DELAY et du LFO ; `syncWord` du DELAY
  porté, non câblé.
- TAP/SET du DELAY.
- Mètre ACTIVE du COMP.
- Lampe Drive de l'AMP : imprimée allumée, non câblée.
- DELAY : ligne du moteur de nd-matrix-1, pas du firmware (exception validée
  par l'utilisateur) ; ping-pong, filtres, ANALOG et effets de feedback ASSUMED.
- COMP FAST sans effet, comme le firmware.
- Rotary : hors périmètre.
