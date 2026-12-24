# Études ouvertes BZ-16 Manual

Version @VERSION@ (preview)

## 1. Introduction

BZ-16 is a synthesizer that computes the sound of a struck or bowed metal plate from physics.

- **Sound from shape:** you set the height of the plate (a Bézier surface) and its outline (a Bézier curve). BZ-16 computes how a plate of that shape vibrates and plays it. The 16 in the name is the number of control points (4 × 4) that set the height.
- **Change the shape while it sounds:** turning the Morph knob bends a flat plate into a curved one (with Drum it changes the tension, with Bar the undercut; a small caption under the knob shows the current meaning). All the partials move with the shape.
- **Three ways to excite the plate:** strike it with a mallet (Mallet), rub it with a bow (Bow), or pick up its vibration and feed it back into the plate (Feedback). Bow and Feedback keep sounding while you hold the key.
- **Draw your own shape:** move the height control points and the outline to make a new plate (Shape page).

**How to read this manual**

- Hover over a button to see a short description.
- "JA / EN" at the top right switches the display between Japanese and English. Knob and option names stay in English so that they match the names shown in your DAW.
- BZ-16 is a physical model, so with some settings the bow or feedback may not sound at the intended pitch. See chapter 12.

## 2. Overview

![Figure 1 Overview (Position page)](images/en/main.png)

From left to right, the top row has:

1. **Page tabs:** Shape / Modulation / Position / Scope / Effects. Each page covers one part of the sound. The Shape page opens first.
2. **Mini Scope:** shows or hides the small scope at the bottom (chapter 8).
3. **Mini Keyboard:** shows or hides the keyboard at the bottom (chapter 10).
4. **Factory...:** selects a factory preset (chapter 11).
5. **Save... / Load...:** saves the settings to a file and loads them (chapter 11).
6. **About:** shows the version, the licence (GNU AGPLv3), links to the source code and the full licence text, the components used and the preset folder. Please include the version when you report a problem. Close it with "×", the Esc key or a click outside the box.
7. **Window size (100% etc.):** choose from 75% to 200%. You can also drag the bottom-right corner (or the window edge, if your DAW allows it). The size is remembered for next time. Sizes that do not fit on your screen are disabled.
8. **JA / EN:** display language.

The strip just below the top row holds the plate, exciter and output settings (chapter 4). It can be used on every page.

At the bottom are the output waveform and spectrum (Mini Scope, chapter 8) and the keyboard (chapter 10).

![Figure 2 About](images/en/about.png)

## 3. How BZ-16 works

### Plates and modes

A struck plate vibrates in several fixed patterns at once, called **modes**. Each mode has its own frequency (pitch) and decay rate, and together they make the timbre of the plate. Unlike strings and pipes, the mode frequencies of a metal plate are not whole-number multiples of each other, which gives a bell- or gong-like sound.

BZ-16 computes these modes from the shape of the plate with the finite element method, and plays 40 of them together (80 when you strike the Drum with a mallet). It shifts the pitch of the whole plate to match the key you play.

- With the mallet, the lowest mode sounds at the pitch of the key (with Edge set to Free, the lowest mode of the flat plate; with Clamped, the lowest mode of the shape at the moment you play).
- With the bow and feedback, the bowed mode (Bow mode) sounds at the pitch of the key.

### What is played and its shape (Body, Shape, Morph)

- **Body** selects what is played: **Plate** (a metal plate), **Drum** (a stretched membrane, see below), or **Bar** and **Rod** (bars and rods, see below).
- **Shape** selects the shape of that body. Its choices depend on Body (Plate shape, Drum shape, Bar shape, Rod shape; these are the names shown in a DAW).
- For Plate, Shape is the kind of curved surface: Dome, Saddle, Gutter, Free (an irregular surface), or Custom (the shape drawn on the Shape page).
- **Morph** is the amount of bending, from a flat plate (0) to the selected surface (1). At Morph 1 the surface rises 15 mm from its lowest to its highest point.
- With Custom, if the drawn heights equal a preset such as Dome (and the outline is the rounded square), it sounds exactly the same as that shape.

When the plate bends, only the modes that stretch the plate rise sharply in pitch; the others barely change. So turning Morph reshuffles the order of the partials. Morph also acts on notes that are already sounding.

### Edge

Edge appears only for Plate, to the right of Shape.

- **Free:** the edge of the plate moves freely (a hanging plate). This is the basic BZ-16 plate.
- **Clamped:** the edge is fixed to a frame (like a drum skin, the edge neither moves nor tilts). A plate of the same size has a different set of modes and a different timbre.

A clamped plate rises a lot in pitch when it bends. At Morph 1 its lowest mode goes up by about 21 semitones on Dome, about 14 on Gutter and about 5 on Saddle (a free plate hardly changes).

- The pitch is matched to the key using the shape at the moment you play, so if you set Morph before playing, the note is in tune.
- Moving Morph while a note sounds moves its pitch a lot (more than an octave and a half on Dome). This is how the plate behaves.
- Edge is fixed when you play a note. With the Plate Custom shape, switching Edge recomputes the drawn shape (a few seconds to about 10 seconds; until then it plays with the previous edge).

### Drum

The **Drum** body is a flat plate with a clamped edge under tension. Like a drum skin, the more you stretch it, the more it sounds like a membrane.

- **Morph** is the tension, not the amount of bending. 0 is the flat clamped plate (the same sound as a flat plate with Edge set to Clamped) and 1 is almost a membrane. In between, the overtones move gradually from the plate's to the membrane's.
- Turning Morph does not change the pitch: the lowest mode stays at the pitch of the key and only the overtones change. A real drum goes up in pitch when tightened, but here that would move the note by several octaves as Morph changes.
- The edge is always clamped (Edge is not shown).
- **Shape** (Drum shape) selects the outline of the membrane. **Standard** is the rounded square; **Custom** is the outline drawn on the Shape page (you can make a round drum, for example). The heights are not used.
  - With a Custom outline, the membrane for that outline is computed (about 25 to 30 seconds; until then it plays the rounded square membrane). The Shape page shows the progress.
  - The drawn outline is shared with the Plate Custom shape. Switching between the Plate Custom and the Drum Custom also recomputes.
- With the rounded square outline, the Mid Bow mode of the bow and feedback plays a slightly higher mode than Mid on a clamped plate (the clamped plate's mode bows poorly around Morph 0.5). With other outlines the modes are chosen per outline, as on a clamped plate.
- The air around the head can be approximated with Air, and the air inside a closed shell with Kettle (both on the Modulation page). The ring of the shell itself (a wooden or metal tube) can be added with Shell. With Air Off it sounds more metallic than a real drum.

### Bars and rods (Bar and Rod)

The **Bar** and **Rod** surfaces play a bar or a rod instead of a plate. Both ends are free (a suspended bar).

- **Bar:** a straight rectangular aluminium bar, 40 cm long. **Morph** is the depth of the undercut. At 0 the bar is uncut (overtone ratios 1 : 2.76 : 5.40, a plain bar); at 1 the middle is cut deep like a marimba or vibraphone bar, and the ratios become about 1 : 4 : 10. Turning Morph changes only the overtone series, not the pitch.
  - **Shape** (Bar shape) selects the undercut. **Standard** is the built-in undercut above; **Custom** is the undercut drawn on the Shape page (chapter 5). With Custom, Morph 0 is the uncut bar and 1 the drawn profile.
- **Rod:** a round steel rod (60 cm long, 8 mm across) bent into a shape. **Shape** (Rod shape) selects the shape. Morph has no effect.

| Shape | Form |
|---|---|
| Straight | A straight round rod |
| Fork | A rod bent into a U in the middle (a tuning fork) |
| Triangle | A rod bent into a triangle |
| Helix | A coil of three turns |
| Wire | A freely bent wire |
| Custom | The bend and twist drawn on the Shape page (chapter 5) |

- Every shape has its lowest mode tuned to the key; the shape changes the overtone series.
- The strike, bow and pickup points are fixed and cannot be moved (chapter 7).
- A bar or rod has no edge, so Edge is not shown. The Drum settings on the Modulation page (Tension bend, Air and so on) have no effect either.
- For the bow and feedback, Low, Mid and High are modes chosen per shape that bow well. With Helix, Low is the second-lowest mode (the lowest one cannot be bowed).

### Excitation (Exciter)

- **Mallet:** strikes the plate once. It keeps ringing after you release the key until it dies away.
- **Bow:** keeps rubbing the plate. The selected mode keeps sounding while you hold the key.
- **Feedback:** picks up the vibration of the plate, passes only the band around the selected mode, and feeds it back into the plate (like an E-bow). It keeps sounding while you hold the key.

**Bow mode** selects the mode that the bow and feedback play: Low, Mid or High, i.e. a low, middle or high mode. The choice changes the timbre a lot.

## 4. Common settings (the strip below the top row)

The strip below the top row is shown on every page. From left to right it has four groups:

- **Body:** Body, Shape, Edge (Plate only), Material, Morph, Decay
- **Exciter:** Exciter, Mallet, Bow mode, Hardness, Pressure, Speed
- **Output:** Width, Volume
- **Unison:** Unison, Detune, Spread

Settings that have no effect with the current choices are greyed out and cannot be changed.

| Setting | Greyed out |
|---|---|
| Exciter is Mallet | Bow mode, Pressure, Speed |
| Exciter is Bow | Mallet, Hardness |
| Exciter is Feedback | Mallet, Hardness, Speed |
| Body is Rod | Morph |

The Shape slot shows the one shape choice for the current Body. Edge appears only when Body is Plate.

**Options**

| Name | What it does |
|---|---|
| Body | What is played (Plate / Drum / Bar / Rod, chapter 3). Set when a note starts; sounding notes keep theirs |
| Shape (Plate) | The plate surface (Dome / Saddle / Gutter / Free / Custom: the shape drawn on the Shape page). Set when a note starts |
| Shape (Drum) | The membrane outline (Standard: the rounded square / Custom: the outline drawn on the Shape page). Set when a note starts |
| Shape (Bar) | The undercut (Standard: the built-in undercut / Custom: the undercut drawn on the Shape page, chapter 5) |
| Shape (Rod) | The rod shape (Straight / Fork / Triangle / Helix / Wire / Custom, chapter 3). Set when a note starts |
| Edge | The plate edge (Free / Clamped, chapter 3). Shown only for Plate, to the right of Shape. Fixed when you play a note. With Clamped, the plate on the Position page shows the edge as a frame |
| Exciter | How the plate is played (Mallet / Bow / Feedback). Set when a note starts |
| Bow mode | Mode played by the bow and feedback (Low / Mid / High). Set when a note starts |
| Mallet | Kind of mallet (Classic / Felt / Rubber / Wood / Metal). Set when a note starts |
| Material | Material (Aluminium / Steel / Brass / Glass / Wood / Plastic). Changes how long the plate rings and how long the high partials last. The frequency ratios do not change |

**Knobs**

| Name | What it does |
|---|---|
| Morph | Amount of bending, from a flat plate (0) to the surface (1). The tension with Drum, the undercut with Bar; no effect with Rod. The caption under the knob shows the current meaning (Bend / Tension / Undercut). Also acts on sounding notes |
| Hardness | Mallet hardness. Harder means a shorter contact and a brighter sound |
| Pressure | Bow pressure, or feedback strength (×0.7 to ×3). With the bow, higher pressure (and lower Speed) gives more harmonics; too much may stop the intended mode from sustaining. With feedback it makes the sound louder (about +9 dB at ×3) |
| Speed | Bow speed (×0.5 to ×1.4). Lower speed gives more harmonics, but at ×0.5 to ×0.6 high notes can take up to about 2 s to build up |
| Decay | Length of the ring (×0.25 to ×4) |
| Width | Stereo width. 0 gives the same sound in both channels; 1 uses the left and right pickups as they are |
| Volume | Overall volume (−36 to +12 dB). The factory presets are matched in loudness (about −30 LUFS) |
| Unison | Number of voices stacked per note (1 to 8). Each note uses this many of the 16 voices, so Unison 4 allows 4 notes at once. The stacked voices are slightly detuned and panned, which adds beating and width. The volume stays about the same as with one voice |
| Detune | Pitch spread of the stacked voices (0 to 50 cents, half the difference between the outermost). It also affects notes already playing. Bowed and feedback sounds are close to pure tones, so their beating is deep |
| Spread | Stereo spread of the stacked voices (0 to 100%) |

**Mallets**

- **Classic:** strikes with a fixed force pulse. Hardness changes the contact time (4 ms to 0.3 ms at C4).
- **Felt / Rubber / Wood / Metal:** BZ-16 computes the collision from the mass and springiness of the mallet. Felt is soft and gets brighter the harder you play. Wood and Metal are hard and give a bright, clicky attack. Hardness scales their contact time from ×2 (0) to ×1/2 (1).

**Materials**

| Material | Sound |
|---|---|
| Aluminium | The basic material. About 5 seconds around C4 |
| Steel | Long, and the high partials last too |
| Brass | Long in the low range; the high partials die away quickly |
| Glass | The high partials last well |
| Wood | Short and muffled |
| Plastic | Like an acrylic sheet: the shortest and driest (about 0.3 s around C4). The high partials do not die away as abruptly as with Wood |

With the bow and feedback, the bowed mode keeps sounding whatever the material. The material mainly shows in the ring after you release the key.

**When the bow or feedback did not sustain**

If a bowed or fed-back note did not sustain the selected mode, an orange message appears at the right end of the strip (chapter 12).

## 5. Shape page (viewing and drawing the shape)

![Figure 3 Shape page](images/en/shape.png)

This page shows the shape that is playing (selected with Body and Shape), and lets you draw it when Shape is Custom. For every Body the layout is the same: the 3D view on the left, the editing in the middle and the description on the right.

| Body | What you draw |
|---|---|
| Plate | The plate heights (Height) and outline (Outline) |
| Drum | The membrane outline (Outline only; the Height tab is hidden) |
| Bar | The undercut (see "Drawing the bar undercut" below) |
| Rod | The bend and twist (see "Drawing the rod shape" below) |

While Shape is not Custom, the pictures show the shape that is playing and are view only (no points, nothing to drag). An orange line on the right names the current shape. Press **Edit as Custom** at the top of the middle column to copy the current shape to Custom, switch Shape to Custom and start drawing. This replaces the Custom shape drawn before (there is no confirmation). Rod Wire cannot be expressed as Custom, so the button is disabled for it. For Drum, the membrane is drawn flat.

When Body is Bar or Rod, the page shows the bar or rod instead of the plate.

- Left: a 3D view of the bar or rod. Drag to rotate, use the wheel to zoom, double-click to reset. The X, Y and Z axes are shown at the lower left. Bar is drawn with its thickness exaggerated twice, and its undercut follows Morph. The strike, bow and pickup points are marked.
- Right: the overtone ratios (to the lowest mode) and the modes played by the bow and feedback (ratios for Low, Mid and High). For Rod, also the strike, bow and pickup points (as fractions of the length).
- The drawn shape (Height, Outline) is for the Plate and Drum Custom shapes and is not used by Bar or Rod.

**Drawing the bar undercut (Bar Shape: Custom)**

When Body is Bar, an undercut editor appears in the middle. It shows the bar from the side at Morph 1: the top face is flat and the lower line is the undercut (thickness not exaggerated).

- Drag the five points from the centre to the end up or down to change the thickness (symmetric; the hollow points on the left half are mirrors and move the same point). The thickness ranges from 10% to 100%. Double-click to return to the initial profile (about the same as Standard at Morph 1).
- The points can be moved only when Shape is Custom. The dotted line is Standard at Morph 1; the orange line is the shape at the current Morph.
- Morph 0 is the uncut bar and 1 the drawn profile; in between, the thickness changes linearly. The lowest mode is always tuned to the key.
- **Setting the overtone ratios:** enter the ratios of the 2nd and 3rd modes in "Overtones 1 : □ : □" and press **Tune** to find an undercut with those ratios (a few seconds). **Marimba 1:4:10** and **Xylophone 1:3:6** are the usual tunings of those bars. If the ratios cannot be reached, the closest undercut is used (the result is shown below). **Reset** returns to the initial profile.
- The calculation runs when you release the mouse (about 1 second, Tune about 3 seconds). Until it finishes, the previous undercut plays. When done it shows "Ready (s) at Morph 1: 1 : x : y".
- The level is matched to the Standard bar at the same Morph. With deep undercuts, bow Mid and High may not sustain in the high range (shown on screen; chapter 12).
- The drawn undercut is saved with the project and in presets (`"barcustom"`).

**Drawing the rod shape (Rod Shape: Custom)**

When Body is Rod, a bend and twist editor appears in the middle. Draw the **bend** (curvature, upper graph) and the **twist** (torsion, lower graph) along the length of the rod, and the rod takes that shape. The 3D view on the left follows the shape even while you drag.

- Left is the start of the rod and right the end. Drag the 13 points of each graph up or down (bend ±100, twist ±60, in 1/m). Double-click a point to set it to 0. Bend alone gives a shape in a plane; adding twist makes it three-dimensional.
- The length always stays 60 cm; only the shape changes, like bending a wire. A bend of 100 is a curve with a 1 cm radius.
- The points can be moved only when Shape is Custom. Otherwise the graphs show an approximation of the bend and twist of the current shape (Straight to Helix).
- **Preset...** loads a starting shape. Straight, Fork, Triangle and Helix approximate the fixed shapes (Fork and Helix have almost the same overtone ratios; Triangle has rounded corners and its 4th ratio is about 5% lower). Wire cannot be drawn with 13 points, so **Free** (a freely bent curve) is offered instead.
- The calculation runs when you release the mouse (0.3 to 1 second). Until it finishes, the previous shape plays (Straight at first).
- The modes played by the bow and feedback (Low, Mid, High) are chosen for each shape: the mode that bows most stably among ratios to the lowest mode below 1.5 (Low), 1.5 to 5 (Mid) and 5 to 12 (High). Their ratios are shown on the right. If one does not bow well, the page says it may not sustain.
- The strike, bow and pickup points are the same as on Straight; the pickup directions are chosen per shape.
- The level is matched by calculation to Straight (mallet, bow) and Fork (feedback). Shapes with near-equal pairs of modes (Straight, the rounded Triangle and so on) may differ from the fixed shapes by about ±5 dB.
- The drawn shape is saved with the project and in presets (`"rodcustom"`, 13 bend and 13 twist values).

### Height

- Drag one of the 4 × 4 control points up or down to change the height. Hold Shift to move it finely. Double-click to set it to 0.
- Heights are relative. However you draw, the difference between the highest and lowest points is always 15 mm.
- The control points span the rectangle around the outline. The Height picture is stretched so the points form a square, so a long, narrow outline looks wider. The Outline picture and the 3D view on the left show the true proportions.
- "Preset..." copies the Flat, Dome, Saddle, Gutter or Free shape.

### Outline

- Drag any of the 8 outline points (squares) to change the outline of the plate. Moves that make the outline cross itself, or that make it too thin, are not accepted.
- The plate area is the same for every outline (0.06 m²).
- "Preset..." offers Rounded square (the starting outline), Circle, Ellipse, Bar, Rounded rectangle, Rounded triangle, Peanut, Drop, Clover and Half moon.
- When the outline changes, BZ-16 chooses the modes played by the bow and feedback (Low, Mid, High) again for that outline. Their numbers appear in the status line.

### Calculation

The calculation starts shortly after you release the mouse. It takes from a few seconds to about 10 seconds, depending on the computer.

- You can keep playing during the calculation. A rough version becomes playable first ("Preview playing"), and the exact shape replaces it when it is finished.
- With the bow or feedback, about 1 second is added to work out how to bow the new shape.
- When it is finished, "Ready (seconds)" appears. If a mode is hard to bow on this shape, its name is shown.
- The drawn shape is also computed again when a project is opened. Until it is ready, Custom plays a flat plate.
- When your DAW renders offline, BZ-16 waits for the drawn shape before it renders (the render may seem to pause for a few seconds to about 30 seconds at the start). It does not wait in a real-time render, so start one after "Ready" appears.
- Switching Edge also recomputes the drawn shape for that edge. For a clamped shape, the "Ready" line says "clamped edge".

### 3D view

The view on the left shows the drawn shape in 3D. It is for viewing only.

- Drag to rotate freely. Use the wheel to zoom, and double-click to return to the starting view.
- The height is exaggerated 5 times ("Height x5" at the top right). The lower left shows the directions of the X, Y and Z axes.

## 6. Modulation page

![Figure 4 Modulation page (factory preset "Drum - Snare")](images/en/modulation.png)

The upper row (Morph modulation) bends the plate on each note, separately for each note. This is added to the bending set by Morph and the mod wheel. The lower row is described in the "Drum, release, pitch bend and mallet lows" section below.

| Name | What it does |
|---|---|
| Env amount | How much the envelope bends the plate (−1 to 1) |
| Env attack | Time to rise from 0 to the maximum (0 to 2 s) |
| Env decay | Time to fall from the maximum back to 0 (0.05 to 10 s). At the far right, Hold, it does not fall back |
| LFO rate | Speed of the wobble (0.05 to 10 Hz) |
| LFO depth | Depth of the wobble (0 to 0.5) |

- Playing a sounding note again restarts the envelope and the LFO.
- The bow and feedback are tuned to the shape after the movement settles (after the envelope returns; the centre of the LFO).

### Drum, release, pitch bend and mallet lows

| Name | What it does |
|---|---|
| Tension bend | How far the pitch rises right after a mallet hits the Drum (0 to 7 semitones at velocity 1). Off: no effect |
| Air | How much the air around the Drum affects it (0 to 1). Off: no effect |
| Kettle | Air inside a closed Drum shell (0 to 1; 1 is a 10 cm deep shell, higher is shallower). Off: no effect |
| Shell | How much the Drum shell rings (0 to 1). Off: no effect |
| Shell tune | Pitch of the shell resonances (−12 to +12 semitones) |
| Snare | Snare wires under the Drum (0 to 1, the weight of the wires). Off: no effect |
| Release mute | Stops the ring when the key is released, like a hand on the plate. The value is the time it takes to die away (about 0.1 s at 1). Off: it keeps ringing as before |
| Bend range | Pitch range of the pitch bend wheel at its ends (0 to 24 semitones, ±2 at first). Off (0): no effect |
| Low bright | Brightness of mallet notes below C4. Turning it up shortens the time the mallet touches the plate on low notes. Off: as before |

- **Tension bend:** a drumhead stretches more the harder it is hit, so its tension and pitch rise. As the vibration dies away the pitch falls back to the key, so each hit swoops down.
  - The rise grows with the square of the velocity (a quarter at velocity 0.5).
  - Higher notes die away sooner, so they also fall back sooner.
  - It works only with a mallet on the Drum (otherwise it is greyed out). With the bow or feedback the vibration keeps going, so the pitch would stay off.
- **Air:** a drumhead is so light that it carries the air around it along, and it also loses energy by sending sound out. Air approximates this.
  - The weight of the air lowers each mode a little (by a different amount per mode, so the overtones shift) and shortens the ring. At 1 the head is about as light as a thin plastic head.
  - Ring length (C4, mallet, time to fall 40 dB): about 2.8 s with Air Off, 1.1 to 1.8 s at 0.5, 0.8 to 1.6 s at 1 (shorter at lower Morph).
  - With a mallet the lowest mode stays tuned to the key. The energy lost by sending sound out is set to 1/10 of the computed value. At the full value this mode died almost at once and you mainly heard the second mode (9 to 11 semitones up), so the pitch did not match the key.
  - With the bow or feedback the driven mode is tuned to the key (it gets no air damping, which would make it hard to sustain). The other modes ring shorter.
  - Limits of the approximation: the head is treated as set in a large wall, radiating from both sides (no shell). The 1/10 above was chosen by ear and has no physical basis. The way modes affect each other through the air is left out.
  - It works only on the Drum (otherwise it is greyed out).
- **Kettle:** treats the back of the head as closed by a shell (like a timpani kettle) and adds the spring of the air inside.
  - When the head squeezes the air inside, the air pushes back, so modes that move the whole head the same way (the centre going up and down) rise in pitch. Modes whose halves move in opposite directions do not change the volume, so they stay put.
  - At Kettle 1 the lowest mode rises about 1.3 to 1.4 times (5 to 6 semitones). It is then re-tuned to the key, so the other modes move closer to it and the overtones change (ratio of the second mode at Morph 1: 1.58 with Off, 1.14 at Kettle 1).
  - With the bow or feedback, the driven mode is tuned to the key after the coupling.
  - It can be used together with Air (air outside and inside the head).
  - Limits of the approximation: the pressure inside the shell is taken as the same everywhere (no resonances of the air inside). A shell stops sound from the back of the head, but Air still radiates from both sides.
  - It works only on the Drum (otherwise it is greyed out).
- **Shell and Shell tune:** add the ring of the shell itself (a wooden or metal tube).
  - The head pumping the air inside (the part where the whole head moves the same way) drives three shell resonances (about 0.75, 1.6 and 2.7 times the key). They follow the key, and Shell tune moves all three together.
  - At Shell 1 the shell is about −9 to +4 dB relative to the head with a mallet (depending on Shell tune, Morph and mallet).
  - With the bow or feedback it is quieter (1/4): a sustained note is a single mode, so the shell adds no new partials and would only make it louder.
  - It works even with Kettle Off.
  - Limits of the approximation: the pitches and ring times of the shell resonances are fixed choices, not computed from a shell size or material. Nothing feeds back from the shell to the head.
  - It works only on the Drum (otherwise it is greyed out).
- **Snare:** stretches snare wires under the head.
  - The wires are pressed lightly against the head. Hit hard, and they leave the head and slap back, adding a buzz. Soft hits barely rattle (at C4 the buzz starts around velocity 0.3).
  - The wires are five points on a straight line through the centre of the head. On a drawn outline the points follow the outline.
  - The value is the weight of the wires. It is taken when the key is played and does not change sounding notes.
  - With the bow or feedback the wires keep rattling, so their sound is quieter (1/4). On bow Low the wires can take away enough energy that the note does not sustain (a notice appears).
  - Limits of the approximation: on a real snare the wires touch the bottom head; here they touch the single head directly. The buzz is the difference between the speeds of the wires and the head, added to the output.
  - It works only on the Drum (otherwise it is greyed out).
- **Release mute:** works on every body and exciter. Mallet notes can ring only while the key is held. While the sustain pedal is down, releasing the key does not stop them.
- **Bend range:** works on every body and exciter. It moves the pitch of all sounding notes, including released ones that are still ringing. It is saved in presets.
- **Low bright:** mallet only, on every body. The effect grows as you go down from C4; notes from C4 up do not change. The level is kept about the same. With mallets that are already hard, such as Metal, the change is smaller. It takes effect from the next note you strike.

## 7. Position page

Moves where the plate is struck, where it is bowed, and where the sound is picked up (Figure 1).

- **S (strike):** where the mallet hits.
- **B (bow):** where the bow touches, and where feedback pushes the plate.
- **L, R (pickups):** where the left and right channels pick up the sound.

Drag the markers on the plate, or use the knobs on the right (X and Y, in cm). Double-click a marker to return it to its starting position. Changes also act on sounding notes.

The plate shows the current shape seen from above, coloured by height (blue is low, orange is high).

- The colour range is fixed at a 15 mm rise. At Morph 0 the plate is a single flat colour; as Morph goes up, the colour differences and contour lines (every 1.5 mm) increase.
- The mod wheel is included. The envelope and LFO from the Modulation page are not, because they differ from note to note.
- The surface name and the amount of bending are shown below the plate. With Edge set to Clamped, "Clamped" is added. Drum shows a flat plate, with "(tension)" after the amount.

- Points not used by the current exciter are drawn faintly.
- **Pickup:** Auto uses the default pickups (different points for the mallet and the bow). Manual uses the L and R points. Moving L or R while in Auto switches to Manual.
- When the Plate or Drum Custom shape has a different outline, the points follow the outline.
- With Edge set to Clamped, and with Drum, the edge hardly moves, so a strike point or a (Manual) pickup near the edge gives a quieter sound (on a free plate it is the opposite: the edge moves the most). A warning appears on the right when a point is close to the clamped edge: "quieter" below about −9 dB of the default point, "almost no sound" below about −18 dB.
- With Edge set to Clamped, the edge is drawn as a thick frame. On a clamped plate no single bow position can play Low, Mid and High, so while B stays at its starting position, each Bow mode uses its own point that bows well (the picture shows that point). Once you move B, every Bow mode uses that point. The Auto pickups also switch to points chosen for the clamped plate. Drum works the same way, except that with the rounded square outline its Mid bow point and Auto pickups differ from Clamped (Mid plays a different mode; see chapter 3).

**Bars and rods (Bar, Rod)**

When Body is Bar or Rod, the page draws the bar or rod instead of the plate (Figure 5). Bar is seen from the side (thickness exaggerated three times), and its undercut follows Morph. Rod is seen from above at an angle.

- The strike, bow and pickup points are fixed and cannot be moved (dragging, the knobs and Pickup have no effect).
- The pickups L and R are at the two ends of the rod (except Wire L, at 0.175 of the length). With Shape Custom the drawn shape is shown and the points are the same as on Straight. Each pickup senses the vibration in a direction chosen per shape so that every mode is picked up well. The bow (B) is near one end, except that Triangle Mid and High bow at 1/5 of the length (High barely bows near the end).

![Figure 5 Position page (Body Rod, Shape Triangle)](images/en/rod.png)

**Warnings**

If the bow point is close to a node (a line that does not move) of the bowed mode, the bow and feedback cannot work well, and a warning appears on the right.

- "is on a node": it will not sustain here.
- "is close to a node": it may not sustain, or sound quiet (bow only).

## 8. Scope page

![Figure 6 Scope page](images/en/scope.png)

Shows the output waveform (top) and spectrum (bottom), averaged over the left and right channels.

- **Span:** the length of waveform shown. Auto (2 cycles) estimates the period of the sound and shows two cycles. The partials of a metal plate are not whole-number multiples, so the period sometimes cannot be found; then 10 ms is shown. You can also choose 2 to 50 ms.
- **Normalize:** scales the waveform to the full height (the factor is shown at the top right).
- **Freeze:** stops the display.
- Hover over the spectrum to see the frequency, note name, deviation in cents and level (dB) of the nearest peak. Use it to see the order of the modes, or to check that the bow or feedback sounds at the intended pitch.
- The display is computed only while the Scope page is open.

### Mini Scope

- **Mini Scope** in the top row shows a small waveform and spectrum at the bottom (above the keyboard) on every page. Span is Auto and Normalize is on.
- Showing it makes the window taller. It is shown at first, and the setting is saved with the project.
- It is hidden while the Scope page is open, and the Scope page uses the space.

## 9. Effects page

![Figure 7 Effects page (Chorus and Reverb on)](images/en/effects.png)

Effects on the output. They follow Volume and run from left to right (Chorus → Flanger → Delay → Reverb). The check box next to each name turns that effect on or off. An effect that is off is not computed, so it adds no CPU load. Switching an effect on or off crossfades briefly, so there is no click.

- **FX:** turns all effects on or off at once, for comparing the sound with and without them. FX is not saved in presets.
- The knobs of an effect that is off are greyed out.

### Chorus

Adds a slightly delayed, wavering copy to widen the sound. The left and right copies waver in opposite directions.

- **Rate:** speed of the wavering (Hz).
- **Depth:** depth of the wavering. At 100% the delay moves by ±5 ms.
- **Mix:** how much of the wavering copy to mix in. Strongest at 50%.
- **Auto Gain:** the switch at the right of the name. It makes up the level lost by the effect (on by default). It matches the louder parts, so the sweep still rises and falls. The make-up is limited to −12 to +12 dB. Off: no make-up.

### Flanger

Sweeps a very short delay, which moves a comb of peaks and notches across the spectrum (the "whoosh" of a jet). The right channel sweeps a quarter cycle later.

- **Rate:** speed of the sweep (Hz).
- **Depth:** depth of the sweep. The delay moves between 0.1 and 1.9 times Manual.
- **Manual:** centre delay (ms). Shorter values space the notches wider, higher up the spectrum.
- **Feedback:** amount fed back. Higher values sound more resonant. Negative values swap peaks and notches for a hollow sound.
- **Mix:** how much flanged sound to mix in. The notches are deepest at 50%.
- **Auto Gain:** the switch at the right of the name. It makes up the level lost by the effect (on by default). It matches the louder parts, so the sweep still rises and falls. The make-up is limited to −12 to +12 dB. Off: no make-up.

The notches remove part of the sound, so the level drops (with a sustained bowed note it also rises and falls with the sweep). Auto Gain makes up most of the drop, but since it matches the louder parts, the sound may still be slightly quieter in the notches.

### Delay

Repeats the sound after a delay.

- **Time:** delay time (1–2000 ms), used when Sync is Off.
- **Feedback:** how much is repeated.
- **Tone:** cuts the highs of the repeats. Lower values make each repeat duller.
- **Mix:** how much delayed sound to mix in.
- **Sync:** delay length in beats of the DAW tempo. D is dotted and T is triplet. If the tempo is unknown, 120 is used.
- **Ping-Pong:** bounces the repeats between left and right.

### Reverb

Adds the reverberation of a room or hall.

- **Pre-Delay:** time before the reverberation starts (ms).
- **Size:** size of the room.
- **Decay:** time for the reverberation to fall by 60 dB (seconds).
- **Damping:** how fast the highs of the reverberation fade. Lower values fade faster.
- **Low Cut:** cuts the lows that go into the reverb.
- **Width:** stereo width of the reverberation.
- **Mix:** how much reverberation to mix in.

## 10. Playing

### On-screen keyboard (Mini Keyboard)

- **Mini Keyboard** in the top row shows or hides the keyboard row at the bottom. Hiding it makes the window shorter.
- It starts shown in the Standalone version and hidden in the VST3 version. The setting is saved with the project.
- The keyboard covers the full MIDI range (C-1 to G9). Where you click sets the velocity (lower is stronger).
- **Bend / Wheel / Press:** vertical sliders on the screen that stand in for the pitch bend wheel (it springs back to the centre), the mod wheel and aftertouch.

### Computer keyboard

- Play with the keys A W S E D F T G Y H U J K O L P ;. The note of A is shown in the keyboard row.
- "Oct -" and "Oct +", or the Left and Right arrow keys, change the octave. This also works while the keyboard is hidden.
- If the keys do not play, click the on-screen keyboard first.

### MIDI

| Input | What it does |
|---|---|
| Notes (0–127) | Pitch. Velocity sets the mallet strength and how fast the bow starts (faster when stronger) |
| Mod wheel (CC1) | Moves Morph from the knob value up to 1 |
| Pitch bend | Moves the pitch up and down. The range is Bend range on the Modulation page (±2 semitones at first) |
| Sustain pedal (CC64) | Holds notes released while the pedal is down until you lift it. Bow and feedback notes keep sounding; on mallet notes Release mute does not start |
| Aftertouch (channel and poly) | Bow pressure, bow speed and feedback strength, up to ×1.3 |

Up to 16 notes can sound at once. Beyond that, the oldest note is stopped. Bow and feedback notes whose keys are held are kept as long as another note can be stopped (notes held only by the pedal are stopped before notes whose keys are held).

## 11. Presets

### Factory presets

Select them with "Factory..." in the top row. They also appear in your DAW's program list. The first part of the name is the category:

- **Mallet:** struck sounds.
- **Bow:** bowed sounds.
- **Feedback:** feedback sounds.
- **Morph:** sounds whose shape changes as they play, through Morph or Modulation.
- **Bar, Rod:** bars and rods (Marimba Bar, Tuning Fork, Triangle and others).
- **Drum:** Drum sounds, using Tension bend, Air, Kettle, Shell, Snare and Release mute (Timpani, Wood Tom, Snare, Bowed Kettle and others). The round ones take about 25 to 30 seconds of computing after you select them before they sound with their outline.

### Saving and loading

- "Save..." saves all parameters and the drawn shape (height and outline) in one file (.bz16; the contents are JSON text). Load... also reads the older .json files.
- The effect settings (chapter 9) are saved too. The FX switch is not.
- "Load..." loads one. Files saved by older versions can be loaded too. Settings missing from the file keep their current values, except the strike, bow and pickup positions and the mallet type, which return to their defaults, Edge, which becomes Free, and the effects, which are all turned off. The factory presets also have the effects off. The single Surface choice of earlier versions is converted to Body and Shape (Drumhead becomes Drum, with Drum Shape set to Custom if an outline was drawn). Projects are converted the same way.
- The default folder is "Documents\\Etudes ouvertes\\BZ-16\\Presets". BZ-16 remembers the last folder you used. "Open" in the About window opens this folder.

## 12. When the bow or feedback does not sound

BZ-16 computes the friction between the bow and the plate from physics. As with a real instrument, under some conditions the bow cannot drive the selected mode, and another mode sounds or the sound stops. This is not a fault but a property of the physical model.

If a note did not sustain the selected mode, the right end of the strip below the top row shows a message like this for a few seconds:

> G9: the bow / feedback did not sustain the Mid mode.

**Conditions that make it hard, and what to try**

| Condition | What to try |
|---|---|
| The bow point is close to a node of the bowed mode (warning on the Position page) | Move the bow point (B). Double-click it to return it to the start |
| A mode is hard to bow on the drawn shape (shown on the Shape page) | Choose another Bow mode. Change the shape slightly |
| Very high notes on a bent plate | Set Bow mode to Low. Reduce Morph |
| Extreme bow pressure or speed | Bring Pressure and Speed closer to 1 |

**High notes on a bent plate**

On a flat plate (Morph 0), every surface plays at the intended pitch over the full MIDI range. On a bent plate (Morph 1), the bow may lose to a lower mode from the following notes upwards (measured with Pressure and Speed at 1 and the default bow position):

| Plate shape (Morph 1) | Hard to bow from |
|---|---|
| Dome | Mid: F8 (note 113) |
| Saddle | Mid: A#8 (note 118) |
| Gutter | Mid: B8 (note 119), High: G#6 (note 92) |
| Free | None |

With bars and rods, High on Bar at Morph 1 and on the Helix rod may fail to bow at C7 (note 96) (checked once per octave over notes 36–96; everything else kept sounding). With a deep undercut drawn with Bar Shape: Custom (overtone ratios such as 1 : 2 : 4), Mid and High may drop to a lower mode at notes 84–96. With Rod Shape: Custom, some shapes may not sustain in the low or high range (with the Free preset, Low at notes 36 and 48; with Triangle, Mid and High at notes 84–96).

With Edge set to Clamped, the bow and feedback keep sounding in the high range as well (checked on all surfaces at Morph 0 and 1). Drum also kept sounding at Morph 0, 0.5 and 1 over notes 36–96.

## 13. Performance

- With 16 notes sounding at once, the CPU load is about 15–20% of one core (measured on a Ryzen 9 8940HX). Drum with Snare and the other extras can reach about 30–35%. All four effects together add less than 1%.
- Internally, BZ-16 runs at twice your DAW's sample rate.
- The drawn shape is computed on a separate thread, so the sound does not stop during the calculation.
