#pragma once
// What the editor says of a part of the rack while the mouse rests on it: one or two sentences of plain
// French, the panel's words as printed (asked for by the user on 2026-12-16: "on a toujours pleins de leds
// qui ne s'allument pas, on ne sait pas ce qu'elles font"). It says what the plugin does, not what the Stage
// 4's manual says where they differ; a function that is not built says "pas encore disponible".
// A control a Morph moves says its values instead (morphText).
// Framework-free: tests/hover_text_test.cpp fails on a part without a text and on a text without a part.

#include "PanelBridge.h"
#include "RackGesture.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

namespace nordvst::hover {

/** A text and the parts that share it, each "<kind> <id>" and apart by ';': the ids are RackLayout.h's (the
    manifest's, guessed from the nearest word: several name another function), an arrow's its selector and
    option, or the word it is printed beside and its side, a display key's its name in kDisplayNames. */
struct Text {
    std::string_view parts, text;
};

/** What a click hits on the MENU display (the editor's MenuParts). */
enum class Display {
    none, program, programArrows, layer, layerSquare, layerArrows, list, browse, note,
    exit, row, rowArrows, sortNum, sortAbc, sortCat, listLayer,
    splitPoint, splitNote, splitFade, splitArrows, tempo, tempoArrows, tap, sync, transpose, transposeArrows,
    letter, letterCase, category, erase, insert, categoryRow, categoryArrows, store, bankArrows, slotArrows,
    bendRow, bendArrows, menu, settingsPages, settingsRow, settingsFolder, settingsArrows, reset, yes, no, count
};
inline constexpr std::array<std::string_view, std::size_t(Display::count)> kDisplayNames{
    "", "program", "program arrows", "layer", "layer square", "layer arrows", "LIST", "BROWSE", "NOTE",
    "EXIT", "row", "row arrows", "Num", "Abc", "Cat", "list layer",
    "split point", "split note", "split xfade", "split arrows", "tempo", "tempo arrows", "TAP", "KBS", "transpose", "transpose arrows",
    "letter", "letter case", "store category", "Del", "Ins", "category row", "category arrows", "STORE", "bank arrows", "slot arrows",
    "bend row", "bend arrows", "SETUP", "settings pages", "settings row", "settings folder", "settings arrows", "RESET", "YES", "NO"};

inline constexpr Text kTexts[] = {
    // --- PIANO ---------------------------------------------------------------------------------------
    {"lamp piano/FX FOCUS", "FX FOCUS : s'allume quand les effets que vous réglez sont ceux du piano."},
    {"key piano/ON;lamp piano/ON", "ON : allume ou éteint toute la section piano. Éteinte, ses voyants de couche le sont aussi ; rallumée ici, elle retrouve ses couches. Une touche déjà tenue sonne jusqu'à ce que vous la lâchiez."},
    {"fader piano/A", "Volume de la couche A du piano. Glissez ou tournez la molette de la souris, Maj pour un réglage fin, double-clic pour revenir au volume de départ."},
    {"fader piano/B", "Volume de la couche B du piano. Glissez ou tournez la molette de la souris, Maj pour un réglage fin, double-clic pour revenir au volume de départ."},
    {"ladder piano/A", "Le niveau du son qui sort de la couche A du piano."},
    {"ladder piano/B", "Le niveau du son qui sort de la couche B du piano."},
    {"key piano/SUSTPED;lamp piano/A", "ON/OFF : cliquez pour régler la couche A du piano, maintenez pour l'allumer ou l'éteindre. Section éteinte : un clic l'allume avec cette couche seule. Voyant allumé : en marche ; clignotant : réglée à côté de l'autre."},
    {"key piano/PSTICK;lamp piano/B", "ON/OFF : cliquez pour régler la couche B du piano, maintenez pour l'allumer ou l'éteindre. Section éteinte : un clic l'allume avec cette couche seule. Voyant allumé : en marche ; clignotant : réglée à côté de l'autre."},
    {"lamp piano/SUSTPED", "SUSTPED : allumé, la pédale de sustain tient les notes de cette couche. Cliquez pour changer."},
    {"lamp piano/PSTICK", "PSTICK : allumé, la molette de pitch fait monter ou descendre cette couche de deux demi-tons. Cliquez pour changer."},
    {"key piano/STRING RES", "ACOUSTICS : change SOFT REL et STRING RES à chaque clic. Seul SOFT REL s'entend, STRING RES n'est pas encore disponible."},
    {"lamp piano/SOFT REL 2", "SOFT REL : allumé, la fin des notes change quand vous relâchez les touches, plus douce sur un piano acoustique. Reste éteint si le piano chargé n'en a pas."},
    {"lamp piano/SOFT REL", "STRING RES, la résonance des cordes : pas encore disponible, ce voyant reste éteint."},
    {"lamp piano/KB TOUCH", "PED NOISE, le bruit de la pédale : pas encore disponible, ce voyant reste éteint."},
    {"key piano/1;lamp piano/1;lamp piano/2", "UNISON : élargit et désaccorde légèrement le piano, de 1 (discret) à 3 (marqué). Les deux voyants ensemble, c'est 3 ; aucun, c'est éteint."},
    {"key piano/HEAVY;lamp piano/KB TOUCH 2;lamp piano/HEAVY", "KB TOUCH : la force qu'il faut pour jouer fort. HEAVY en demande le plus, LIGHT le moins ; les deux voyants ensemble, c'est LIGHT."},
    {"key piano/1 2;lamp piano/1 2;lamp piano/2 2", "DYN COMP : remonte les notes jouées doucement, de 1 (un peu) à 3 (beaucoup). Les deux voyants ensemble, c'est 3 ; aucun, c'est éteint."},
    {"key piano/BRIGHT;lamp piano/TIMBRE;lamp piano/MID;lamp piano/SOFT", "TIMBRE : la couleur du piano, brillante, médium ou douce. Deux voyants ensemble, c'est le réglage écrit entre eux, DYNO1 ou DYNO2 ; aucun, c'est le son d'origine. Certains pianos n'en ont que quelques-uns, ou aucun."},
    {"key piano/KB ZONE", "OCTAVE SHIFT : descend la couche du piano d'une octave. Maj + clic : KB ZONE, la plage de zones précédente. Si SPLIT est éteint, le premier clic l'allume."},
    {"key piano/KB ZONE 2", "OCTAVE SHIFT : monte la couche du piano d'une octave. Maj + clic : KB ZONE, la plage de zones suivante. Si SPLIT est éteint, le premier clic l'allume."},
    {"lamp piano/KB ZONE;lamp piano/KB ZONE 2;lamp piano/KB ZONE 3;lamp piano/KB ZONE 4", "KB ZONE : les zones du clavier où joue cette couche du piano, quand SPLIT est allumé. Cliquez sur un voyant pour n'en garder qu'une, encore une fois pour tout le clavier. Plusieurs zones : Maj + clic sur OCTAVE SHIFT."},
    {"key piano/INFO;arrow piano/CLAV ELECTRIC;arrow piano/CLAV UPRIGHT;arrow piano/CLAV GRAND;arrow piano/CLAV CLAV;arrow piano/CLAV DIGITAL;arrow piano/CLAV MISC", "PIANO SELECT : la flèche allumée est la famille du piano chargé. Cliquez sur une flèche pour charger un piano de sa famille, ou sur la touche pour passer à la famille suivante."},
    {"lamp piano/INFO", "INFO : cliquez pour lire le type, la version et la taille du piano sur l'écran. Allumé tant que la page est ouverte."},
    {"dial piano/LIST", "MODEL : passe au piano suivant ou précédent. Glissez vers le haut ou le bas."},
    {"lamp piano/LIST", "LIST : cliquez pour voir la liste des pianos sur l'écran. Allumé tant qu'elle est ouverte."},

    // --- SYNTH: layers and keyboard --------------------------------------------------------------------
    {"lamp synth/FX FOCUS", "FX FOCUS : s'allume quand les effets que vous réglez sont ceux du synthé."},
    {"key synth/ON;lamp synth/ON", "ON : allume ou éteint toute la section synthé. Éteinte, ses voyants de couche le sont aussi ; rallumée ici, elle retrouve ses couches. Une touche déjà tenue sonne jusqu'à ce que vous la lâchiez."},
    {"fader synth/A", "Volume de la couche A du synthé. Glissez ou tournez la molette de la souris, Maj pour un réglage fin, double-clic pour revenir au volume de départ."},
    {"fader synth/B", "Volume de la couche B du synthé. Glissez ou tournez la molette de la souris, Maj pour un réglage fin, double-clic pour revenir au volume de départ."},
    {"fader synth/C", "Volume de la couche C du synthé. Glissez ou tournez la molette de la souris, Maj pour un réglage fin, double-clic pour revenir au volume de départ."},
    {"ladder synth/A", "Le niveau du son qui sort de la couche A du synthé."},
    {"ladder synth/B", "Le niveau du son qui sort de la couche B du synthé."},
    {"ladder synth/C", "Le niveau du son qui sort de la couche C du synthé."},
    {"key synth/SUSTPED;lamp synth/A", "ON/OFF : cliquez pour régler la couche A du synthé, maintenez pour l'allumer ou l'éteindre. Section éteinte : un clic l'allume avec cette couche seule. Voyant allumé : en marche ; clignotant : réglée à côté d'une autre."},
    {"key synth/PSTICK/RNG▼;lamp synth/B", "ON/OFF : cliquez pour régler la couche B du synthé, maintenez pour l'allumer ou l'éteindre. Section éteinte : un clic l'allume avec cette couche seule. Voyant allumé : en marche ; clignotant : réglée à côté d'une autre."},
    {"key synth/PAN▼;lamp synth/C", "ON/OFF : cliquez pour régler la couche C du synthé, maintenez pour l'allumer ou l'éteindre. Section éteinte : un clic l'allume avec cette couche seule. Voyant allumé : en marche ; clignotant : réglée à côté d'une autre."},
    {"lamp synth/SUSTPED", "SUSTPED : allumé, la pédale de sustain tient les notes de cette couche. Cliquez pour changer."},
    {"lamp synth/PSTICK/RNG▼", "PSTICK/RNG : allumé, la molette de pitch fait monter ou descendre cette couche. Cliquez pour changer, maintenez pour choisir de combien."},
    {"lamp synth/PAN▼ 2", "PAN : cliquez pour placer la couche à gauche ou à droite avec le premier potard sous l'écran. Allumé tant que ce réglage est à l'écran."},
    {"key synth/KB HOLD;lamp synth/KB HOLD", "KB HOLD : allumé, les notes continuent quand vous lâchez les touches, jusqu'aux prochaines que vous jouez."},
    {"lamp synth/EXCLUDE", "EXCLUDE : allumé, KB HOLD ne tient pas les notes de cette couche. Cliquez pour changer."},
    {"key synth/ARP RUN;lamp synth/ARP RUN", "ARP RUN : lance ou arrête l'arpégiateur. Allumé, il joue les notes que vous tenez l'une après l'autre."},
    {"lamp synth/KB SYNC", "KB SYNC : allumé, l'arpège repart du début à la première touche que vous jouez. Cliquez pour changer."},
    {"key synth/OCTAVE SHIFT", "OCTAVE SHIFT : descend la couche du synthé d'une octave. Maj + clic : KB ZONE, la plage de zones précédente. Si SPLIT est éteint, le premier clic l'allume."},
    {"key synth/OCTAVE SHIFT 2", "OCTAVE SHIFT : monte la couche du synthé d'une octave. Maj + clic : KB ZONE, la plage de zones suivante. Si SPLIT est éteint, le premier clic l'allume."},
    {"lamp synth/KB ZONE;lamp synth/KB ZONE 2;lamp synth/KB ZONE 3;lamp synth/KB ZONE 4", "KB ZONE : les zones du clavier où joue cette couche du synthé, quand SPLIT est allumé. Cliquez sur un voyant pour n'en garder qu'une, encore une fois pour tout le clavier. Plusieurs zones : Maj + clic sur OCTAVE SHIFT."},

    // --- SYNTH: the display's dials, MODE and WAVEFORM ---------------------------------------------------
    {"dial synth/LFO", "Change la première valeur affichée sur l'écran du synthé, celle de gauche. Glissez vers le haut ou le bas."},
    {"dial synth/LIST", "Change la valeur du milieu de l'écran du synthé. Glissez vers le haut ou le bas."},
    {"dial synth/LIST 2", "Change la valeur de droite de l'écran du synthé. Glissez vers le haut ou le bas. Quand c'est le sample, Maj + glisser : garde vos réglages."},
    {"lamp synth/LIST 2;lamp synth/LIST 3", "LIST : cliquez pour voir la liste des samples sur l'écran, quand la couche est en SAMPLES. Allumé tant qu'elle est ouverte."},
    {"key synth/ANALOG;lamp synth/ANALOG;lamp synth/SAMPLES", "MODE : la couche joue un son échantillonné (SAMPLES) ou un son de synthétiseur (ANALOG). Le voyant allumé montre lequel."},
    {"key synth/SOUND;lamp synth/SELECT", "WAVEFORM SELECT : met à l'écran le choix du son de base, forme d'onde en ANALOG ou sample en SAMPLES. Allumé tant que ce choix est à l'écran."},
    {"lamp synth/INIT", "SOUND INIT : cliquez pour remettre la couche du synthé sur un son simple, point de départ d'un nouveau son. Ce voyant ne s'allume jamais."},

    // --- SYNTH: ARPEGGIATOR/GATE, VOICE, VIBRATO -----------------------------------------------------------
    {"knob synth/RATE/TIME", "RATE/TIME : la vitesse de l'arpège."},
    {"lamp synth/MST CLK", "MST CLK : allumé, l'arpège suit le tempo général et RATE/TIME choisit sa division. Cliquez pour changer."},
    {"key synth/PATTERN;lamp synth/ARP;lamp synth/POLY", "Le mode de l'arpégiateur : ARP joue les notes une par une, POLY joue l'accord entier à chaque pas. GATE n'est pas encore disponible."},
    {"lamp synth/VOICE", "PATTERN : allumé, l'arpège suit un rythme, à choisir avec le potard de droite sous l'écran. Cliquez pour changer."},
    {"knob synth/RANGE", "RANGE : de combien l'arpège monte au-dessus des notes tenues. L'écran va de 0 à 10, comme le Stage : 2.5 ajoute une octave, 5.0 deux, 7.5 trois ; entre deux, une à trois notes de plus."},
    {"key synth/SECTION 3;lamp synth/MENU", "MENU : met à l'écran le sens de l'arpège, et ses rythmes au clic suivant. Allumé tant que cette page est à l'écran."},
    {"lamp synth/VIBRATO", "SECTION : allumé, les trois couches du synthé partagent les réglages de l'arpégiateur. Cliquez pour changer."},
    {"key synth/LEGATO;lamp synth/MONO;lamp synth/LEGATO", "VOICE : une seule note à la fois. MONO relance le son à chaque touche, LEGATO lie les notes jouées sans lâcher ; aucun voyant, vous pouvez jouer des accords."},
    {"lamp synth/LO", "LO : en MONO ou LEGATO, c'est la touche tenue la plus basse qu'on entend. Cliquez pour l'allumer, encore une fois pour l'éteindre."},
    {"lamp synth/HI", "HI : en MONO ou LEGATO, c'est la touche tenue la plus haute qu'on entend. Cliquez pour l'allumer, encore une fois pour l'éteindre."},
    {"knob synth/GLIDE", "GLIDE : le temps que met une note pour glisser vers la suivante, en MONO ou LEGATO."},
    {"key synth/ON 2;lamp synth/A.T.;lamp synth/DLY;lamp synth/ON 2", "VIBRATO : avec la molette (WHL), après un délai (DLY) ou toujours (ON). Deux voyants ensemble, c'est le réglage écrit entre eux : l'aftertouch (A.T.) ou la pédale (PED)."},
    {"key synth/MENU;lamp synth/MENU 2", "MENU : met à l'écran la vitesse, la profondeur et le délai du vibrato. Allumé tant que cette page est à l'écran."},

    // --- SYNTH: LFO ------------------------------------------------------------------------------------------
    {"key synth/SECTION;lamp synth/PAN▼", "WAVEFORM : change la forme du mouvement du LFO, qui fait bouger le son tout seul. Le voyant est allumé tant qu'elle est à l'écran."},
    {"lamp synth/SECTION", "SECTION : allumé, les trois couches du synthé partagent les réglages du LFO et bougent ensemble. Cliquez pour changer."},
    {"knob synth/MOD AMT", "MOD AMT : de combien le LFO fait bouger le son."},
    {"knob synth/RATE/TIME 2", "RATE/TIME : la vitesse du LFO."},
    {"lamp synth/MST CLK 2", "MST CLK : allumé, le LFO suit le tempo général et RATE/TIME choisit sa division. Cliquez pour changer."},
    {"key synth/OSC CTRL;lamp synth/FILTER 2;lamp synth/FILTER 3", "Ce que le LFO fait bouger : la hauteur (OSC PITCH), le timbre (OSC CTRL) ou, les deux voyants ensemble, le filtre (FILTER). Aucun voyant : le LFO ne fait rien."},

    // --- SYNTH: OSCILLATORS, FILTER, AMP, UNISON ------------------------------------------------------------------
    {"key synth/ENV TO PITCH;lamp synth/LIST", "PITCH/SMP : met à l'écran l'accord de la couche, en demi-tons et en finesse. Allumé tant que ces réglages sont à l'écran."},
    {"lamp synth/ENV TO PITCH", "ENV TO PITCH : allumé, l'enveloppe de l'oscillateur fait bouger la hauteur des notes au lieu du timbre. Cliquez pour changer."},
    {"knob synth/OSC CTRL", "OSC CTRL : change le timbre de la forme d'onde. Sans effet sur un sample."},
    {"key synth/VELOCITY;lamp synth/ENVELOPE", "ENVELOPE : met à l'écran comment le timbre évolue pendant chaque note. Allumé tant que cette page est à l'écran."},
    {"lamp synth/VELOCITY", "VELOCITY : allumé, plus vous jouez fort, plus l'enveloppe de l'oscillateur agit. Cliquez pour changer."},
    {"knob synth/ENV AMT", "ENV AMT : de combien l'enveloppe fait bouger le timbre ou la hauteur, dans un sens ou dans l'autre. Au milieu, rien ne bouge."},
    {"key synth/SECTION 2;lamp synth/TYPE", "TYPE : met à l'écran le type du filtre, son suivi du clavier et sa saturation. Allumé tant que cette page est à l'écran."},
    {"lamp synth/SECTION 2", "SECTION : allumé, les trois couches du synthé partagent les réglages du filtre. Cliquez pour changer."},
    {"key synth/VELOCITY 2;lamp synth/FILTER 4", "ENVELOPE : met à l'écran comment le filtre s'ouvre et se ferme pendant chaque note. Allumé tant que cette page est à l'écran."},
    {"lamp synth/VELOCITY 2", "VELOCITY : allumé, plus vous jouez fort, plus l'enveloppe ouvre le filtre. Cliquez pour changer."},
    {"knob synth/ENV AMT 2", "ENV AMT : de combien l'enveloppe ouvre le filtre à chaque note."},
    {"knob synth/FREQ", "FREQ : où le filtre coupe le son. Avec un filtre LP, plus bas, le son est plus sourd."},
    {"knob synth/RES/FREQ HP", "RES/FREQ HP : fait ressortir les fréquences là où le filtre coupe, jusqu'à le faire siffler."},
    {"key synth/ON 3;lamp synth/FILTER", "FILTER ON : allume ou éteint le filtre de cette couche. Éteint, le son passe tel quel."},
    {"key synth/VELOCITY 3;lamp synth/AMP", "ENVELOPE : met à l'écran comment le volume de chaque note monte, descend et s'éteint. Allumé tant que cette page est à l'écran."},
    {"lamp synth/1;lamp synth/2", "VELOCITY : à quel point jouer fort joue plus fort, de 1 à 3 (les deux voyants). Éteints, toutes les notes ont le même volume ; cliquez pour changer."},
    {"key synth/1;lamp synth/1 2;lamp synth/2 2", "UNISON : épaissit le son avec des copies désaccordées, de 1 (discret) à 3 (large). Les deux voyants ensemble, c'est 3 ; aucun, c'est éteint."},

    // --- every morphable knob's small green lamp -----------------------------------------------------------------
    {"lamp synth/RATE/TIME;lamp synth/RANGE;lamp synth/OSC PITCH;lamp synth/RATE/TIME 2;lamp synth/OSC CTRL;lamp synth/ENV AMT;"
     "lamp synth/ENV AMT 2;lamp synth/FREQ;lamp synth/RES/FREQ HP;lamp layer/RATE;lamp layer/AMOUNT;lamp layer/RATE 2;"
     "lamp layer/AMOUNT 2;lamp layer/DRIVE;lamp layer/FREQ;lamp layer/FEEDBACK;lamp layer/TEMPO;lamp layer/DRY;lamp layer/DRY 2",
     "S'allume quand un Morph du son chargé fait bouger ce potard, avec la molette, l'aftertouch ou la pédale : plus il l'éloigne de son réglage, plus il brille. Pour en régler un : WHEEL, A.T. ou CTRLPED."},

    // --- MORPH ASSIGN, SPLIT, MST CLK, TRANSP -----------------------------------------------------------------------
    {"key menu/WHEEL;lamp menu/WHEEL", "WHEEL : règle les Morphs de la molette. Cliquez, tournez un potard jusqu'à la valeur d'arrivée, puis recliquez, ou Échap. Double-clic sur le potard : plus de Morph. Maj + clic ici les efface tous."},
    {"key menu/A.T.;lamp menu/A.T.", "A.T. : règle les Morphs de l'aftertouch. Cliquez, tournez un potard jusqu'à la valeur d'arrivée, puis recliquez, ou Échap. Double-clic sur le potard : plus de Morph. Maj + clic ici les efface tous."},
    {"key menu/CTRLPED;lamp menu/CTRLPED", "CTRLPED : règle les Morphs de la pédale. Cliquez, tournez un potard jusqu'à la valeur d'arrivée, puis recliquez, ou Échap. Double-clic sur le potard : plus de Morph. Maj + clic ici les efface tous."},
    {"lamp menu/CLEAR MORPH", "CLEAR MORPH : cliquez pour effacer les Morphs de WHEEL, A.T. ou CTRLPED, selon celui qui est allumé. Ce voyant ne s'allume jamais."},
    {"key menu/ON/SET▼", "SPLIT : partage le clavier en zones, chaque couche jouant dans les siennes. Cliquez pour l'allumer ou l'éteindre, maintenez pour régler les points."},
    {"lamp menu/ON/SET▼ 2", "Allumé quand SPLIT est en marche et que son point du bas (Low) sert."},
    {"lamp menu/ON/SET▼", "Allumé quand SPLIT est en marche et que son point du milieu (Mid) sert."},
    {"lamp menu/ON/SET▼ 3", "Allumé quand SPLIT est en marche et que son point du haut (High) sert."},
    {"lamp menu/SET KEY", "SET KEY : cliquez pour choisir sur l'écran les notes où le clavier se partage. Allumé tant que la page est ouverte."},
    {"key menu/TAP/SET▼;lamp menu/TAP/SET▼", "MST CLK : tapez le tempo en cliquant plusieurs fois en rythme, ou réglez-le sur l'écran. Si l'hôte donne un tempo, c'est le sien qui compte. Allumé tant que la page est ouverte."},
    {"key menu/ON/SET▼ 2;lamp menu/ON/SET▼ 4", "TRANSP : allumé, tout ce que vous jouez est transposé, jusqu'à 6 demi-tons. Cliquez pour l'allumer ou l'éteindre, maintenez pour régler de combien."},
    {"lamp menu/PANIC", "PANIC : cliquez pour couper toutes les notes si l'une reste bloquée. Le voyant s'allume un court instant."},

    // --- STORE, PRESET LIBRARY, PROGRAM, MASTER -----------------------------------------------------------------------
    {"key menu/STORE", "STORE : enregistre le programme dans vos programmes, d'un seul clic. Maj + clic pour choisir d'abord son nom et sa place."},
    {"lamp menu/STORE", "STORE : ce voyant ne s'allume jamais, le bouton enregistre d'un seul clic."},
    {"lamp menu/STORE AS...", "STORE AS : cliquez pour enregistrer le programme sous le nom et à la place de votre choix. Allumé jusqu'à ce qu'il soit enregistré."},
    {"key menu/PIANO;lamp menu/PIANO", "PRESET LIBRARY : montre sur l'écran la liste des presets de piano, et la referme. Allumé tant qu'elle est ouverte."},
    {"key menu/SYNTH;lamp menu/SYNTH", "PRESET LIBRARY : montre sur l'écran la liste des presets de synthé, et la referme. Allumé tant qu'elle est ouverte."},
    {"lamp menu/SECTION PRESET", "SECTION PRESET, un preset pour toute la section à la fois : pas encore disponible, ce voyant reste éteint. PIANO et SYNTH chargent un preset dans une seule couche."},
    {"dial menu/LIST", "PROGRAM : passe au programme suivant ou précédent, ou à la ligne suivante de la liste ouverte. Glissez vers le haut ou le bas."},
    {"lamp menu/LIST", "LIST : cliquez pour voir la liste des programmes sur l'écran. Allumé tant qu'elle est ouverte."},
    {"key menu/PAGE;arrow PAGE left", "Page précédente. Maj + clic sur le bouton : banque précédente. Dans une liste rangée par lettre ou par catégorie, va à celle d'avant."},
    {"key menu/BANK;arrow PAGE right", "Page suivante. Maj + clic sur le bouton : banque suivante. Dans une liste rangée par lettre ou par catégorie, va à celle d'après."},
    {"arrow BANK left", "Banque précédente."},
    {"arrow BANK right", "Banque suivante."},
    {"lamp menu/BANK", "BANK : cliquez sur les flèches de chaque côté pour changer de banque. Ce voyant ne s'allume jamais."},
    {"knob menu/LEVEL", "LEVEL : le volume général, après tous les sons et tous les effets."},
    {"key menu/BYPASS;lamp menu/BYPASS", "BYPASS : allumé, coupe le son du plugin. Les échos et les réverbérations finissent de s'éteindre."},

    // --- LAYER EFFECTS: FX FOCUS -------------------------------------------------------------------------------------------
    {"key layer/ON;lamp layer/ON 6", "LAYER EFFECTS ON : allume ou éteint tous les effets d'un coup. Chaque effet garde son propre ON."},
    {"lamp layer/FOCUS", "FOLLOW FOCUS : allumé, les effets affichés suivent la couche que vous choisissez. Le bouton le coupe et le rallume."},
    {"key layer/ALL FX OFF", "FOLLOW FOCUS : coupé, les effets affichés restent sur leur couche quand vous en choisissez une autre. Cliquez pour changer. Maj + clic : ALL FX OFF."},
    {"lamp layer/ALL FX OFF", "ALL FX OFF : cliquez pour éteindre tous les effets de la couche que vous réglez. Ce voyant ne s'allume jamais."},
    {"key layer/SECTION", "FX FOCUS, PIANO : cliquez pour régler les effets du piano. Si FOLLOW FOCUS est coupé, cliquez encore pour passer à la couche suivante."},
    {"lamp layer/A 2;lamp layer/B 2", "S'allume quand vous réglez les effets de cette couche du piano. Les deux s'allument quand SECTION est allumé."},
    {"lamp layer/SECTION", "SECTION : allumé, les couches PIANO partagent les mêmes effets. Cliquez pour changer."},
    {"key layer/B", "FX FOCUS, SYNTH : cliquez pour régler les effets du synthé. Si FOLLOW FOCUS est coupé, cliquez encore pour passer à la couche suivante."},
    {"lamp layer/A;lamp layer/B;lamp layer/C", "S'allume quand vous réglez les effets de cette couche du synthé. Les trois s'allument quand SECTION est allumé."},
    {"lamp layer/SECTION 2", "SECTION : allumé, les couches SYNTH partagent les mêmes effets. Cliquez pour changer."},

    // --- MOD 1 -----------------------------------------------------------------------------------------------------------------
    {"key layer/ON 2;lamp layer/ON", "ON : allume ou éteint MOD 1. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"knob layer/RATE", "RATE : la vitesse de l'effet. Avec RM, sa hauteur ; avec A-WAH, sa sensibilité à votre jeu."},
    {"knob layer/AMOUNT", "AMOUNT : la force de l'effet MOD 1."},
    {"lamp layer/MST CLK", "MST CLK : allumé, MOD 1 suit le tempo général et RATE choisit sa division. Reste éteint avec RM, A-WAH ou PED ; cliquez pour changer."},
    {"key layer/VARIATION", "Passe à l'effet MOD 1 suivant. La flèche allumée montre lequel joue."},
    {"lamp layer/A-PAN", "VARIATION : allumé, une autre version de l'effet, pour A-PAN, TREM, RM et A-WAH. Cliquez pour changer."},
    {"lamp layer/PED", "PED : allumé, votre pédale commande WAH ou PUMP à la place du mouvement automatique. Cliquez pour changer."},
    {"lamp layer/GLOBAL 4", "GLOBAL : allumé, un seul MOD 1 traite toutes les couches ensemble. Cliquez pour changer."},
    {"arrow layer/WAH RM", "RM : un son métallique, de cloche. RATE règle sa hauteur."},
    {"arrow layer/WAH TREM", "TREM : fait trembler le volume."},
    {"arrow layer/WAH APAN", "A-PAN : fait passer le son de gauche à droite."},
    {"arrow layer/WAH AWAH", "A-WAH : un wah qui s'ouvre quand vous jouez plus fort."},
    {"arrow layer/WAH WAH", "WAH : un wah qui s'ouvre et se ferme tout seul, ou avec la pédale quand PED est allumé."},
    {"arrow layer/WAH PUMP", "PUMP : creuse le volume en rythme, ou à chaque coup de pédale quand PED est allumé."},

    // --- MOD 2 -----------------------------------------------------------------------------------------------------------------
    {"key layer/ON 3;lamp layer/ON 2", "ON : allume ou éteint MOD 2. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"knob layer/RATE 2", "RATE : la vitesse de l'effet MOD 2."},
    {"knob layer/AMOUNT 2", "AMOUNT : la force de l'effet MOD 2."},
    {"key layer/VARIATION 2", "Passe à l'effet MOD 2 suivant. La flèche allumée montre lequel joue."},
    {"lamp layer/PHAS", "VARIATION : allumé, une autre version de l'effet MOD 2. Cliquez pour changer."},
    {"lamp layer/GLOBAL 5", "GLOBAL : allumé, un seul MOD 2 traite toutes les couches ensemble. Cliquez pour changer."},
    {"arrow layer/ENS CHOR", "CHOR : un chorus, qui épaissit et élargit le son."},
    {"arrow layer/ENS FLANG", "FLANG : un flanger, un balayage qui siffle comme un avion."},
    {"arrow layer/ENS PHAS", "PHAS : un phaser, un balayage doux et tournant."},
    {"arrow layer/ENS VIBE", "VIBE : une ondulation épaisse, entre phaser et vibrato."},
    {"arrow layer/ENS ENS", "ENS : un ensemble de cordes, plus large que le chorus."},
    {"arrow layer/ENS SPIN", "SPIN : le son tourne comme dans un haut-parleur rotatif."},

    // --- AMP SIM/EQ ----------------------------------------------------------------------------------------------------------
    {"key layer/ON 4;lamp layer/ON 3", "ON : allume ou éteint AMP SIM/EQ. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"knob layer/DRIVE", "DRIVE : la saturation, du son propre au son très sale."},
    {"lamp layer/ON 7", "Allumé quand la saturation agit : AMP SIM/EQ en marche et DRIVE au-dessus de 0."},
    {"knob layer/FREQ", "FREQ : la fréquence que MID monte ou baisse. Avec LP FILTER ou HP FILTER, là où le filtre coupe."},
    {"knob layer/BASS", "BASS : plus ou moins de graves. Au milieu, rien ne change."},
    {"knob layer/MID", "MID : plus ou moins de son autour de FREQ. Avec LP FILTER ou HP FILTER, la résonance du filtre (RES)."},
    {"knob layer/TREBLE", "TREBLE : plus ou moins d'aigus. Au milieu, rien ne change."},
    {"key layer/VARIATION 3", "Passe au modèle d'ampli ou de filtre suivant. Aucune flèche allumée : pas de modèle, seulement l'égaliseur et DRIVE."},
    {"lamp layer/TWIN", "VARIATION : allumé, une autre version de l'ampli SMALL, JC ou TWIN. Cliquez pour changer."},
    {"lamp layer/GLOBAL 6", "GLOBAL : allumé, un seul AMP SIM/EQ traite toutes les couches ensemble. Cliquez pour changer."},
    {"arrow layer/JC SMALL", "SMALL : le petit haut-parleur d'un piano électrique."},
    {"arrow layer/JC JC", "JC : un ampli clair et brillant, celui des chorus des années 70."},
    {"arrow layer/JC TWIN", "TWIN : un gros ampli à lampes, riche en aigus."},
    {"arrow layer/JC -", "TO ROTARY, le haut-parleur tournant : pas encore disponible, cette flèche reste éteinte."},
    {"arrow layer/JC LP", "LP FILTER : coupe les aigus au-dessus de FREQ."},
    {"arrow layer/JC HP", "HP FILTER : coupe les graves au-dessous de FREQ."},

    // --- DELAY -----------------------------------------------------------------------------------------------------------------
    {"key layer/GLOBAL;lamp layer/ON 4", "ON : allume ou éteint DELAY, l'écho. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"knob layer/TEMPO", "TEMPO : le temps entre deux répétitions de l'écho."},
    {"lamp layer/MST CLK 2", "MST CLK : allumé, l'écho suit le tempo général et TEMPO choisit sa division. Cliquez pour changer."},
    {"key layer/ANALOG;lamp layer/TAP/SET▼", "TAP/SET : cliquez quatre fois ou plus en rythme pour régler le temps de DELAY. Avec MST CLK, les clics choisissent la division du tempo. Maj + clic : ANALOG."},
    {"lamp layer/ANALOG", "ANALOG : allumé, l'écho sonne comme un vieil appareil et change de hauteur quand vous tournez TEMPO. Cliquez pour changer."},
    {"key layer/VARIATION 4;lamp layer/EFFECTS;lamp layer/VIBE;lamp layer/ENS", "EFFECTS : un effet ajouté à chaque répétition de l'écho. Deux voyants ensemble, c'est l'effet écrit entre eux, FLAM ou SPACE ; aucun, l'écho est simple."},
    {"lamp layer/VARIATION", "VARIATION : allumé, une autre version de l'effet choisi dans EFFECTS. Cliquez pour changer."},
    {"knob layer/FEEDBACK", "FEEDBACK : combien de fois l'écho se répète."},
    {"key layer/PING PONG;lamp layer/HP;lamp layer/LP", "FILTER : chaque répétition perd des graves (HP) ou des aigus (LP). Les deux voyants ensemble, c'est BP : il ne reste que le milieu."},
    {"lamp layer/ON 8", "PING PONG : allumé, les répétitions alternent entre la gauche et la droite. Cliquez pour changer."},
    {"knob layer/DRY", "DRY/WET : le dosage de l'écho, de rien à l'écho seul."},
    {"lamp layer/GLOBAL", "GLOBAL : allumé, un seul DELAY traite toutes les couches ensemble. Cliquez pour changer."},

    // --- COMP, REVERB ------------------------------------------------------------------------------------------------------------
    {"key layer/GLOBAL 2;lamp layer/ON 9", "ON : allume ou éteint COMP, qui égalise les notes fortes et douces. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"lamp layer/ACTIVE", "ACTIVE : s'allume quand le compresseur est en train de baisser le son."},
    {"knob layer/AMOUNT 3", "AMOUNT : la force du compresseur."},
    {"lamp layer/FAST", "FAST : se garde avec le programme, mais ne change pas le son. Cliquez pour changer."},
    {"lamp layer/GLOBAL 2", "GLOBAL : allumé, un seul COMP traite toutes les couches ensemble. Cliquez pour changer."},
    {"key layer/GLOBAL 3;lamp layer/ON 5", "ON : allume ou éteint REVERB, la réverbération. Maj + clic sur le bouton l'applique à toutes les couches à la fois (GLOBAL)."},
    {"key layer/DARK;lamp layer/BRIGHT;lamp layer/DARK", "La couleur de la réverbération : BRIGHT garde plus d'aigus, DARK les étouffe. Aucun voyant, la couleur est neutre."},
    {"key layer/VAR | CHORALE", "Passe à la réverbération suivante. La flèche allumée montre laquelle joue."},
    {"lamp layer/SPRING", "VAR | CHORALE : allumé, une autre version de SPRING, BOOTH et ROOM, ou un léger chœur sur STAGE, HALL et CATH. Cliquez pour changer."},
    {"knob layer/DRY 2", "DRY/WET : le dosage de la réverbération, de rien à la réverbération seule."},
    {"lamp layer/GLOBAL 3", "GLOBAL : allumé, une seule REVERB traite toutes les couches ensemble. Cliquez pour changer."},
    {"arrow layer/HALL ROOM", "ROOM : une pièce, assez courte."},
    {"arrow layer/HALL BOOTH", "BOOTH : une cabine, très courte."},
    {"arrow layer/HALL SPRING", "SPRING : un ressort, comme dans un ampli de guitare."},
    {"arrow layer/HALL STAGE", "STAGE : une scène, naturelle et moyenne."},
    {"arrow layer/HALL HALL", "HALL : une grande salle, longue."},
    {"arrow layer/HALL CATH", "CATH : une cathédrale, très longue."},

    // --- the MENU display ----------------------------------------------------------------------------------------------------------
    {"display program", "Le programme chargé. Un E après son numéro : il a été modifié. Cliquez pour voir la liste des programmes."},
    {"display program arrows", "Programme précédent ou suivant."},
    {"display layer", "Une couche et le son qu'elle joue. Cliquez pour la régler, encore une fois pour voir la liste de ses sons."},
    {"display layer square", "Allume ou éteint cette couche. Le carré est plein quand elle joue."},
    {"display layer arrows", "Son précédent ou suivant pour cette couche."},
    {"display LIST", "LIST : la liste des programmes."},
    {"display BROWSE", "BROWSE : ouvre la fenêtre où chercher les programmes, les pianos, les samples et les presets. Sur un sample, Maj + clic : garde vos réglages."},
    {"display NOTE", "NOTE : ce que le plugin n'a pas pu reprendre du programme chargé."},
    {"display EXIT", "EXIT : referme cette page ou cette liste."},
    {"display row", "Cliquez pour charger ce nom, ou pour ouvrir ce groupe. Sur un sample, Maj + clic : garde vos réglages."},
    {"display row arrows", "Passe au nom précédent ou suivant de la liste."},
    {"display Num", "Num : range la liste par numéro."},
    {"display Abc", "Abc : range la liste par ordre alphabétique. Encore une fois : les lettres."},
    {"display Cat", "Cat : range la liste par catégorie. Encore une fois : les catégories."},
    {"display list layer", "La couche qui recevra le son choisi dans la liste."},
    {"display split point", "Choisit ce point de partage du clavier. Encore une fois : l'enlève ou le remet."},
    {"display split note", "La note où le clavier se partage. Cliquez, puis changez-la avec les flèches ou le potard PROGRAM."},
    {"display split xfade", "Sur combien de touches les deux zones se fondent l'une dans l'autre. Cliquez, puis changez avec les flèches ou le potard PROGRAM."},
    {"display split arrows", "Change la valeur en surbrillance."},
    {"display tempo", "Le tempo général. Glissez vers le haut ou le bas pour le changer."},
    {"display tempo arrows", "Un battement par minute de moins ou de plus."},
    {"display TAP", "TAP : cliquez plusieurs fois en rythme pour donner le tempo."},
    {"display KBS", "KBS : le tempo repart au premier temps quand vous jouez, jamais (Off), après un silence (Soft) ou à chaque reprise (On)."},
    {"display transpose", "De combien de demi-tons tout est transposé. Glissez vers le haut ou le bas pour changer."},
    {"display transpose arrows", "Un demi-ton de moins ou de plus."},
    {"display letter", "Écrit cette lettre dans le nom. Votre clavier d'ordinateur marche aussi."},
    {"display letter case", "Passe des majuscules aux minuscules."},
    {"display store category", "Choisit la catégorie du programme."},
    {"display Del", "Del : efface la lettre sous le curseur."},
    {"display Ins", "Ins : ajoute une espace au curseur."},
    {"display category row", "Donne cette catégorie au programme."},
    {"display category arrows", "Catégorie précédente ou suivante."},
    {"display bend row", "Choisit de combien la molette de pitch fait monter et descendre la couche."},
    {"display bend arrows", "Choix précédent ou suivant."},
    {"display STORE", "STORE : enregistre le programme à cette place."},
    {"display bank arrows", "Banque précédente ou suivante."},
    {"display slot arrows", "Place précédente ou suivante."},
    {"display SETUP", "SETUP : les réglages du plugin. Canaux MIDI, pédales, sorties, taille de la fenêtre, dossier des sons, version."},
    {"display settings pages", "Page de réglages précédente ou suivante. Les boutons PAGE et BANK aussi."},
    {"display settings row", "Choisit ce réglage. Changez-le avec ses flèches ou le potard PROGRAM."},
    {"display settings folder", "Le dossier des sons et des programmes. Cliquez pour en choisir un autre."},
    {"display settings arrows", "Valeur précédente ou suivante."},
    {"display RESET", "RESET : remet tous les réglages à leur valeur d'origine, après confirmation. Les programmes ne bougent pas."},
    {"display YES", "YES : remet les réglages à leur valeur d'origine."},
    {"display NO", "NO : garde les réglages comme ils sont."},
};

/** Calls `f` with each part of `t`. */
template <typename F>
constexpr void eachPart(const Text& t, F f) {
    for (std::size_t from = 0; from <= t.parts.size();) {
        const auto to = std::min(t.parts.find(';', from), t.parts.size());
        f(t.parts.substr(from, to - from));
        from = to + 1;
    }
}

/** The text of part `name`; empty for none. */
[[nodiscard]] inline std::string_view textOf(std::string_view name) {
    for (const auto& t : kTexts) {
        bool found = false;
        eachPart(t, [&](std::string_view part) { found = found || part == name; });
        if (found) return t.text;
    }
    return {};
}

/** Whether a text says its part does nothing yet: "X : pas encore disponible". One that only mentions
    something missing is of a part that works. */
[[nodiscard]] constexpr bool unbuilt(std::string_view text) {
    return text.substr(std::min(text.find(" : "), text.size())).starts_with(" : pas encore disponible");
}

/** Arrow `a`'s id: its selector's and its option's, "-" for the one that has none. */
[[nodiscard]] inline std::string arrowId(const rack::Arrow& a) {
    return std::string(rack::kSelectors[a.selector].id) + " " + (a.option != nullptr ? a.option : "-");
}

/** A printed arrow's, of PAGE or BANK. */
[[nodiscard]] inline std::string arrowId(const rack::KeyArrow& a) {
    return std::string("arrow ") + (a.shift ? "BANK " : "PAGE ") + (rack::kButtons[a.button].action == rack::Button::pageBack ? "left" : "right");
}

[[nodiscard]] inline std::string nameOf(Display d) { return "display " + std::string(kDisplayNames[std::size_t(d)]); }

/** A part of the rack by its name, and the box in rack pixels its text must leave clear. */
struct Part {
    std::string name;
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    bool above = false;   // the side its text goes to: off the key under a lamp or an arrow, off the knob over a Morph lamp
    std::string control{}, param{};   // the knob or the fader it is, or whose Morph lamp it is, and its parameter
};

/** What a control says while a Morph moves it, in place of its text `text`, which names it: its value, where each
    source takes it, and its value now. */
[[nodiscard]] inline std::string morphText(std::string_view text, const std::string& param, const rack::Values& value, const panel::Morph& m) {
    constexpr const char *kThe[] = {"la molette", "l'aftertouch", "la pédale"}, *kBare[] = {"molette", "aftertouch", "pédale"};
    const auto opening = [](std::string word) { return word[0] = char(word[0] - 'a' + 'A'), " " + word; };
    const auto at = [&](float place) { return rack::textAt(param, value, place); };
    std::string ends, without;
    for (int s = 0; s < panel::kMorphSourceCount; ++s) {
        if (m.depths[std::size_t(s)] == 0.0f)
            without += without.empty() ? opening(kBare[s]) : std::string(" et ") + kBare[s];
        else
            ends += (ends.empty() ? opening(kThe[s]) + " le mène à " : std::string(", ") + kThe[s] + " à ") + at(m.end(s));
    }
    return std::string(text.substr(0, std::min(text.find(" : "), text.find(". ")))) + " : réglé à " + at(m.set) + "." + ends + " ; en ce moment, "
           + at(m.now()) + "." + (without.empty() ? "" : without + " : pas de Morph.");
}

/** The part at rack pixel (x, y): what a press would hit (RackGesture.h hit), else a fader's slot or a ladder;
    an empty name for none. */
[[nodiscard]] inline Part partAt(float x, float y, const rack::Values& value, const panel::Focus& focus) {
    using rack::PartKind;
    const auto around = [](std::string name, const auto& p, float halfWidth, float halfHeight, bool above) {
        return Part{std::move(name), p.x - halfWidth, p.y - halfHeight, p.x + halfWidth, p.y + halfHeight, above};
    };
    const auto round = [&](const char* kind, const auto& p) { return around(std::string(kind) + p.id, p, p.radius, p.radius, false); };
    const auto controls = [&](Part p, const auto& control) {
        p.control = p.name, p.param = rack::resolved(control.param, focus);
        return p;
    };
    const auto slot = [](const rack::Fader& f) {
        return Part{std::string("fader ") + f.id, f.x - rack::kFaderHalfWidth, f.top - rack::kFaderHalfHeight, f.x + rack::kFaderHalfWidth,
                    f.bottom + rack::kFaderHalfHeight};
    };
    const auto in = [&](const Part& p) { return x >= p.x0 && x <= p.x1 && y >= p.y0 && y <= p.y1; };
    for (const auto& a : rack::kKeyArrows)   // a press there is its key's (hit); the text stands off the key
        if (const auto p = around(arrowId(a), a, rack::kArrowHalfWidth, rack::kArrowHalfHeight, !a.shift); in(p)) return p;
    const auto at = rack::hit(x, y, value, focus).part;
    const auto i = std::size_t(at.index);
    switch (at.kind) {
    case PartKind::knob: return controls(round("knob ", rack::kKnobs[i]), rack::kKnobs[i]);
    case PartKind::encoder: return round("dial ", rack::kEncoders[i]);
    case PartKind::fader: return controls(slot(rack::kFaders[i]), rack::kFaders[i]);
    case PartKind::button: {
        const auto& b = rack::kButtons[i];
        return {std::string("key ") + b.id, b.x0, b.y0, b.x1, b.y1};
    }
    case PartKind::arrow: return around("arrow " + arrowId(rack::kArrows[i]), rack::kArrows[i], rack::kArrowHalfWidth, rack::kArrowHalfHeight, true);
    case PartKind::lamp: {
        const auto& l = rack::kLamps[i];
        auto p = around(std::string("lamp ") + l.id, l, rack::kLampHalf, rack::kLampHalf, l.kind != rack::Lamp::morph);
        if (l.label[2] > 0.0f)   // and its words
            p.x0 = std::min(p.x0, l.label[0]), p.y0 = std::min(p.y0, l.label[1]), p.x1 = std::max(p.x1, l.label[2]), p.y1 = std::max(p.y1, l.label[3]);
        if (l.kind == rack::Lamp::morph)
            for (const auto& k : rack::kKnobs)
                if (k.param != nullptr && k.param == std::string_view(l.param)) p.control = std::string("knob ") + k.id, p.param = rack::resolved(k.param, focus);
        return p;
    }
    case PartKind::none: break;
    }
    for (const auto& l : rack::kLadders) {   // a segment is 32 pixels from the next
        const Part p{std::string("ladder ") + l.id, l.x[0] - 18.0f, l.y[l.count - 1] - 16.0f, l.x[0] + 18.0f, l.y[0] + 16.0f};
        if (in(p)) return p;
    }
    return {};
}

}  // namespace nordvst::hover
