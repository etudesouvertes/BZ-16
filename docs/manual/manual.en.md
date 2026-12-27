# Études ouvertes BZ-16 Manual

Version @VERSION@ (preview)

## 1. Introduction

BZ-16 is a percussion synthesizer that computes the sound of plates, drumheads, bars, rods, gongs, bundles of rebar and coil springs when struck, and of plucked music box teeth, from physics.

- **Sound from shape:** you set the height of the plate (a Bézier surface) and its outline (a Bézier curve). BZ-16 computes how a plate of that shape vibrates and plays it. The 16 in the name is the number of control points (4 × 4) that set the height.
- **Change the shape while it sounds:** turning the Morph knob bends a flat plate into a curved one (with Drum it changes the tension, with Bar the undercut, with Gong how much the sound swells after a hard hit, with Comb the weight at the tips of the teeth, with Rebar how tightly the bundle is tied, with Spring how the sound is picked up; a small caption under the knob shows the current meaning). All the partials move with the shape.
- **Five kinds of mallet:** Classic strikes with a fixed force; with Felt, Rubber, Wood and Metal, BZ-16 computes how the mallet collides with the plate.
- **Draw your own shape:** move the height control points and the outline to make a new plate (Shape page).

**How to read this manual**

- Hover over a button to see a short description.
- "JA / EN" at the top right switches the display between Japanese and English. Knob and option names stay in English so that they match the names shown in your DAW.

## 2. Overview

![Figure 1 Overview (Position page)](images/en/main.png)

From left to right, the top row has:

1. **Page tabs:** Shape / Modulation / Position / Arp / Scope / Effects. Each page covers one part of the sound. The Shape page opens first.
2. **Mini Scope:** shows or hides the small scope at the bottom (chapter 9).
3. **Mini Keyboard:** shows or hides the keyboard at the bottom (chapter 11).
4. **Factory...:** selects a factory preset (chapter 12).
5. **Save... / Load...:** saves the settings to a file and loads them (chapter 12).
6. **About:** shows the version, the licence (GNU AGPLv3), links to the source code and the full licence text, the components used and the preset folder. Please include the version when you report a problem. Close it with "×", the Esc key or a click outside the box.
7. **Window size (100% etc.):** choose from 75% to 200%. You can also drag the bottom-right corner (or the window edge, if your DAW allows it). The size is remembered for next time. Sizes that do not fit on your screen are disabled.
8. **JA / EN:** display language.

The strip just below the top row holds the body, mallet and output settings (chapter 4). It can be used on every page.

At the bottom are the output waveform and spectrum (Mini Scope, chapter 9) and the keyboard (chapter 11).

![Figure 2 About](images/en/about.png)

## 3. How BZ-16 works

### Plates and modes

A struck plate vibrates in several fixed patterns at once, called **modes**. Each mode has its own frequency (pitch) and decay rate, and together they make the timbre of the plate. Unlike strings and pipes, the mode frequencies of a metal plate are not whole-number multiples of each other, which gives a bell- or gong-like sound.

BZ-16 computes these modes from the shape of the plate with the finite element method, and plays 40 of them together (80 when you strike the Drum with a mallet). It shifts the pitch of the whole plate to match the key you play.

- The lowest mode sounds at the pitch of the key (with Edge set to Free, the lowest mode of the flat plate; with Clamped, the lowest mode of the shape at the moment you play).

### What is played and its shape (Body, Shape, Morph)

- **Body** selects what is played: **Plate** (a metal plate), **Drum** (a stretched membrane, see below), **Bar** and **Rod** (bars and rods, see below), **Gong** (a large round plate, see below), **Comb** (the comb of a music box, see below), **Rebar** (a bundle of steel reinforcing bars, see below), or **Spring** (a coil spring, see below).
- **Shape** selects the shape of that body. Its choices depend on Body (Plate shape, Drum shape, Bar shape, Rod shape, Comb shape, Rebar shape, Spring shape; these are the names shown in a DAW).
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
- Edge is fixed when you play a note. With the Plate Custom shape, switching Edge recomputes the drawn shape (a few seconds to about 10 seconds; until then it plays with the previous edge). A shape that has been computed before switches right away.

### Drum

The **Drum** body is a flat plate with a clamped edge under tension. Like a drum skin, the more you stretch it, the more it sounds like a membrane.

- **Morph** is the tension, not the amount of bending. 0 is the flat clamped plate (the same sound as a flat plate with Edge set to Clamped) and 1 is almost a membrane. In between, the overtones move gradually from the plate's to the membrane's.
- Turning Morph does not change the pitch: the lowest mode stays at the pitch of the key and only the overtones change. A real drum goes up in pitch when tightened, but here that would move the note by several octaves as Morph changes.
- The edge is always clamped (Edge is not shown).
- **Shape** (Drum shape) selects the outline of the membrane. **Standard** is the rounded square; **Custom** is the outline drawn on the Shape page (you can make a round drum, for example). The heights are not used.
  - With a Custom outline, the membrane for that outline is computed (about 20 to 30 seconds for a new outline; until then it plays the rounded square membrane). The Shape page shows the progress.
  - The drawn outline is shared with the Plate Custom shape. Switching between the Plate Custom and the Drum Custom also recomputes.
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
- The strike and pickup points are fixed and cannot be moved (chapter 7).
- A bar or rod has no edge, so Edge is not shown. The Drum settings on the Modulation page (Tension bend, Air and so on) have no effect either.

### Gong

The **Gong** body is a large, thin, flat round bronze plate (3.6 mm thick, free edge). Unlike the other bodies, **a hard hit makes the sound break up, and the highs swell after the hit**. This is the crash of a big gong or tam-tam.

- **The key sets the size, not a pitch.** There is no clear pitch.

| Key | Diameter |
|---|---|
| C2 | 2 m |
| C3 | 1.4 m |
| C4 | 1 m |
| C5 | 71 cm |
| C6 | 50 cm |

- **Morph** is the **Bloom**, how strongly the sound breaks up. 1 is the natural amount; at 0 nothing breaks up and the sound of the hit simply fades. Morph may be at 0 when you first select Gong, so turn it up. You can also open it with the mod wheel or aftertouch while the gong sounds.
- Velocity changes the character as well as the volume. The dynamic range is wider than with the other bodies, and soft hits are very quiet.
- **Repeating a key** hits the same plate while it is still moving. Soft repeated hits build the sound up gradually (a roll).
- **Up to 4 gongs sound at once.** A fifth key stops the oldest one.
- Material changes only how it rings; the weight and stiffness are always bronze. Brass is the closest to a bronze plate.
- There is one shape, so Shape is not shown. The strike and pickup points are fixed too (chapter 7).
- Limits of the approximation: the plate is flat, with no central boss or turned rim. It has little of the very high sound of a cymbal.

### Music box (Comb)

The **Comb** body is the comb of a music box. Pins pluck thin steel teeth fixed at one end, and the box picks up their vibration. Each key has its own tooth.

- **Shape** (Comb shape) is the box. It sets the resonance and how long the notes ring.

| Shape | Box |
|---|---|
| Hand crank | A hand-cranked movement that fits in your palm. Thin, with a short ring |
| Tabletop | The same movement pressed against a table |
| Wooden | A music box in a wooden case |
| Grand | A large cabinet. Wide, with the longest ring |
| Teeth only | No box, just the teeth |

- **Morph** is the **weight at the tips** of the teeth, heavier on the low teeth (real music boxes also weight the tips of their low teeth). More weight moves the overtones higher and further apart. The pitch does not change.
- With **Mallet** set to Classic, a pin lifts the tooth and lets it go. Felt, Rubber, Wood and Metal strike the tooth instead. A higher Hardness is brighter in both cases.
- **Repeating a key** makes the pin touch the tooth, which stops the previous note before the new one, as on a real music box.
- **Two combs:** set Unison to 2 and Detune to 2 or 3 cents to play two combs tuned slightly apart, with a slow shimmer.
- **Pin noise:** **Pin noise** on the Modulation page adds the tick of the pin touching the tooth (chapter 6).
- Material changes only how it rings. Steel is the closest to real teeth.
- The tooth is always plucked at its tip (chapter 7).
- Limits of the approximation: the box resonances, the ring times and the pin noise were set by ear, not measured from real instruments.

### Bundle of rebar (Rebar)

The **Rebar** body is a bundle of steel reinforcing bars (25 mm thick) lying on two timbers on the ground. Hit it with a hammer and the rods knock against each other, rattling until they settle.

- **Shape** (Rebar shape) is the number of rods (7 rods, 12 rods or 19 rods). More rods are heavier and have more places to knock together.
- The **key** sets the length. Each octave up is about 0.7 times as long. Keys below C2 and above C7 have the same length as C2 and C7. There is no clear pitch.

| Key | Length |
|---|---|
| C2 | 4.2 m |
| C3 | 3.0 m |
| C4 | 2.1 m |
| C5 | 1.5 m |
| C6 | 1.1 m |
| C7 | 0.75 m |

- **Morph** is **how tightly the bundle is tied**. At 0 it is loose and rings freely. Turning it up pulls the ties tighter, and the sound gets shorter and duller.
- **Velocity** is the speed of the hammer. Harder hits throw the rods further apart, so they knock together more.
- **Mallet** is the kind of hammer. Classic, a steel hammer, is the basic sound. Metal is a small steel hammer; Rubber and Felt are soft and leave the low weight.
- **Repeating a key** hits the bundle again while it is still sounding.
- **Only one bundle sounds at a time.** Another key stops the one before.
- **Shaking it:** turn up LFO depth on the Modulation page to keep shaking the bundle while you hold the key (chapter 6).
- Material changes only how it rings; the weight and stiffness are always steel. Steel is the natural sound of rebar.
- The strike and pickup points are fixed (chapter 7).
- Limits of the approximation: the ring times, the gaps between the rods and the thump of the ground were set by ear, not measured from a real bundle. The ribs on the surface of the rods are not included.

### Coil spring (Spring)

The **Spring** body is a steel coil spring fixed at both ends. Struck, it goes "pshew": higher sounds travel faster along the wire and reach the ends first.

- **Shape** (Spring shape) is the size of the spring. At C4 the dimensions are:

| Shape | Coil diameter | Wire thickness | Turns |
|---|---|---|---|
| Small | 12 mm | 1.2 mm | 90 |
| Medium | 30 mm | 3 mm | 60 |
| Large | 80 mm | 8 mm | 25 |

- The **key** moves the sound up or down by changing the size of the whole spring, which doubles with each octave down. Keys below C1 use the same size as C1. It does not give a clear musical note.
- **Morph** is **how the sound is picked up**. 0 is a contact microphone at the ends (the thin sound of the wire itself) and 1 is the ring of a thin steel sheet the spring is fixed to. Values between mix the two.
- **Scraping:** turn up **Scrape** on the Modulation page to drag a rod from one end to the other instead of striking (chapter 6).
- **Mallet** is how hard the striking object is. Classic is the basic sound; Felt and Rubber are duller, Wood and Metal brighter.
- **Repeating a key** strikes the spring again while it is still sounding. Up to 8 different keys can overlap.
- Material changes only how it rings. Steel is the natural sound of a spring.
- The strike and pickup points are fixed (chapter 7).
- Limits of the approximation: the ring times, contact times and the sound of the sheet were set by ear, not measured from a real spring. The coils knocking against each other and the change of pitch in large swings are not included.

### Striking (the mallet)

Playing a key strikes once with the mallet. It keeps ringing after you release the key until it dies away (Release mute can stop it on release; chapter 6).

## 4. Common settings (the strip below the top row)

The strip below the top row is shown on every page. From left to right it has four groups:

- **Body:** Body, Shape, Edge (Plate only), Material, Morph, Decay
- **Mallet:** Mallet, Hardness
- **Output:** Width, Volume
- **Unison:** Unison, Detune, Spread

Settings that have no effect with the current choices are greyed out and cannot be changed.

| Setting | Greyed out |
|---|---|
| Body is Rod | Morph |
| Body is Gong | Unison, Detune, Spread; Low bright on the Modulation page; everything on the Position page |
| Body is Comb | Low bright on the Modulation page; everything on the Position page |
| Body is Rebar | Unison, Detune, Spread; Low bright on the Modulation page; everything on the Position page |
| Body is Spring | Unison, Detune, Spread; Low bright on the Modulation page; everything on the Position page |
| Body is not Spring | Scrape on the Modulation page |
| Body is not Comb | Pin noise on the Modulation page |
| Body is not Drum | Tension bend, Air, Kettle, Shell, Shell tune and Snare on the Modulation page |
| Unison is 1 | Detune, Spread |

The Shape slot shows the one shape choice for the current Body (none for Gong). Edge appears only when Body is Plate.

**Options**

| Name | What it does |
|---|---|
| Body | What is played (Plate / Drum / Bar / Rod / Gong / Comb / Rebar / Spring, chapter 3). Set when a note starts; sounding notes keep theirs |
| Shape (Plate) | The plate surface (Dome / Saddle / Gutter / Free / Custom: the shape drawn on the Shape page). Set when a note starts |
| Shape (Drum) | The membrane outline (Standard: the rounded square / Custom: the outline drawn on the Shape page). Set when a note starts |
| Shape (Bar) | The undercut (Standard: the built-in undercut / Custom: the undercut drawn on the Shape page, chapter 5) |
| Shape (Rod) | The rod shape (Straight / Fork / Triangle / Helix / Wire / Custom, chapter 3). Set when a note starts |
| Shape (Comb) | The music box case (Hand crank / Tabletop / Wooden / Grand / Teeth only, chapter 3). Also acts on sounding notes (the ring time changes from the next note) |
| Shape (Rebar) | The number of rods (7 rods / 12 rods / 19 rods, chapter 3). Set when a note starts; sounding notes keep theirs |
| Shape (Spring) | The size of the spring (Small / Medium / Large, chapter 3). Set when a note starts; sounding notes keep theirs |
| Edge | The plate edge (Free / Clamped, chapter 3). Shown only for Plate, to the right of Shape. Fixed when you play a note. With Clamped, the plate on the Position page shows the edge as a frame |
| Mallet | Kind of mallet (Classic / Felt / Rubber / Wood / Metal). Set when a note starts |
| Material | Material (Aluminium / Steel / Brass / Glass / Wood / Plastic). Changes how long the plate rings and how long the high partials last. The frequency ratios do not change |

**Knobs**

| Name | What it does |
|---|---|
| Morph | Amount of bending, from a flat plate (0) to the surface (1). The tension with Drum, the undercut with Bar, the bloom with Gong, the tip weight with Comb, the tightness of the ties with Rebar, how the sound is picked up with Spring (chapter 3); no effect with Rod. The caption under the knob shows the current meaning (Bend / Tension / Undercut / Bloom / Tip weight / Tightness / Mic - sheet). Also acts on sounding notes |
| Hardness | Mallet hardness. Harder means a shorter contact and a brighter sound |
| Decay | Length of the ring (×0.25 to ×4) |
| Width | Stereo width. 0 gives the same sound in both channels; 1 uses the left and right pickups as they are |
| Volume | Overall volume (−36 to +12 dB). The factory presets are matched in loudness (about −30 LUFS) |
| Unison | Number of voices stacked per note (1 to 8). Each note uses this many of the 16 voices, so Unison 4 allows 4 notes at once (Comb draws from 64 voices). The stacked voices are slightly detuned and panned, which adds beating and width. The volume stays about the same as with one voice |
| Detune | Pitch spread of the stacked voices (0 to 50 cents, half the difference between the outermost). It also affects notes already playing |
| Spread | Stereo spread of the stacked voices (0 to 100%) |

**Mallets**

- **Classic:** strikes with a fixed force pulse. Hardness changes the contact time (4 ms to 0.3 ms at C4).
- **Felt / Rubber / Wood / Metal:** BZ-16 computes the collision from the mass and springiness of the mallet. Felt is soft and gets brighter the harder you play. Wood and Metal are hard and give a bright, clicky attack. Hardness scales their contact time from ×2 (0) to ×1/2 (1).

With Gong, every mallet strikes with a fixed force pulse (the collision is not computed). The kind of mallet changes the contact time and the strength. The larger the plate, the longer the contact.

With Comb, Classic plucks the tooth with a pin and the others strike it with a fixed force pulse (chapter 3).

With Rebar, every hammer, including Classic, is computed from its mass and stiffness as it hits the rod. Hardness scales the contact time from ×2 (0) to ×1/2 (1).

With Spring, every mallet strikes with a fixed force pulse, and the kind of mallet changes the contact time. Hardness scales it from ×2 (0) to ×1/2 (1). The level is kept about the same whichever mallet and hardness you choose.

**Materials**

| Material | Sound |
|---|---|
| Aluminium | The basic material. About 5 seconds around C4 |
| Steel | Long, and the high partials last too |
| Brass | Long in the low range; the high partials die away quickly |
| Glass | The high partials last well |
| Wood | Short and muffled |
| Plastic | Like an acrylic sheet: the shortest and driest (about 0.3 s around C4). The high partials do not die away as abruptly as with Wood |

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

- Left: a 3D view of the bar or rod. Drag to rotate, use the wheel to zoom, double-click to reset. The X, Y and Z axes are shown at the lower left. Bar is drawn with its thickness exaggerated twice, and its undercut follows Morph. The strike and pickup points are marked.
- Right: the overtone ratios (to the lowest mode). For Rod, also the strike and pickup points (as fractions of the length).
- The drawn shape (Height, Outline) is for the Plate and Drum Custom shapes and is not used by Bar or Rod.

**Drawing the bar undercut (Bar Shape: Custom)**

When Body is Bar, an undercut editor appears in the middle. It shows the bar from the side at Morph 1: the top face is flat and the lower line is the undercut (thickness not exaggerated).

- Drag the five points from the centre to the end up or down to change the thickness (symmetric; the hollow points on the left half are mirrors and move the same point). The thickness ranges from 10% to 100%. Double-click to return to the initial profile (about the same as Standard at Morph 1).
- The points can be moved only when Shape is Custom. The dotted line is Standard at Morph 1; the orange line is the shape at the current Morph.
- Morph 0 is the uncut bar and 1 the drawn profile; in between, the thickness changes linearly. The lowest mode is always tuned to the key.
- **Setting the overtone ratios:** enter the ratios of the 2nd and 3rd modes in "Overtones 1 : □ : □" and press **Tune** to find an undercut with those ratios (a few seconds). **Marimba 1:4:10** and **Xylophone 1:3:6** are the usual tunings of those bars. If the ratios cannot be reached, the closest undercut is used (the result is shown below). **Reset** returns to the initial profile.
- The calculation runs when you release the mouse (about 1 second, Tune about 3 seconds). Until it finishes, the previous undercut plays. When done it shows "Ready (s) at Morph 1: 1 : x : y".
- The level is matched to the Standard bar at the same Morph.
- The drawn undercut is saved with the project and in presets (`"barcustom"`).

**Drawing the rod shape (Rod Shape: Custom)**

When Body is Rod, a bend and twist editor appears in the middle. Draw the **bend** (curvature, upper graph) and the **twist** (torsion, lower graph) along the length of the rod, and the rod takes that shape. The 3D view on the left follows the shape even while you drag.

- Left is the start of the rod and right the end. Drag the 13 points of each graph up or down (bend ±100, twist ±60, in 1/m). Double-click a point to set it to 0. Bend alone gives a shape in a plane; adding twist makes it three-dimensional.
- The length always stays 60 cm; only the shape changes, like bending a wire. A bend of 100 is a curve with a 1 cm radius.
- The points can be moved only when Shape is Custom. Otherwise the graphs show an approximation of the bend and twist of the current shape (Straight to Helix).
- **Preset...** loads a starting shape. Straight, Fork, Triangle and Helix approximate the fixed shapes (Fork and Helix have almost the same overtone ratios; Triangle has rounded corners and its 4th ratio is about 5% lower). Wire cannot be drawn with 13 points, so **Free** (a freely bent curve) is offered instead.
- The calculation runs when you release the mouse (0.3 to 1 second). Until it finishes, the previous shape plays (Straight at first).
- The strike and pickup points are the same as on Straight; the pickup directions are chosen per shape.
- The level is matched by calculation to Straight. Shapes with near-equal pairs of modes (Straight, the rounded Triangle and so on) may differ from the fixed shapes by about ±5 dB.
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

### Calculation

The calculation starts shortly after you release the mouse. It takes from a few seconds to about 10 seconds, depending on the computer.

- You can keep playing during the calculation. A rough version becomes playable first ("Preview playing"), and the exact shape replaces it when it is finished.
- When it is finished, "Ready (seconds)" appears.
- The result is stored on this computer. When the same shape is used again, for example when you open a project or a preset, it plays without waiting for the calculation.
  - The folder is `%LOCALAPPDATA%\Etudes ouvertes\BZ-16\ShapeCache` (paste it into the address bar of File Explorer to open it). When it grows beyond 200 MB, the least recently used shapes are removed.
  - You can delete this folder. The shapes in your projects and presets are not lost; they are computed again the next time you use them.
  - On another computer, a project's drawn shape is computed once. Until it is ready, Custom plays a flat plate.
- The shapes of the factory presets are already computed, so there is no wait.
- When your DAW renders offline, BZ-16 waits for the drawn shape before it renders (with a shape that has not been computed yet, the render may seem to pause for a few seconds to about 30 seconds at the start). It does not wait in a real-time render, so start one after "Ready" appears.
- Switching Edge also recomputes the drawn shape for that edge. For a clamped shape, the "Ready" line says "clamped edge".

### 3D view

The view on the left shows the drawn shape in 3D. It is for viewing only.

- Drag to rotate freely. Use the wheel to zoom, and double-click to return to the starting view.
- The height is exaggerated 5 times ("Height x5" at the top right). The lower left shows the directions of the X, Y and Z axes.

### With Gong

![Figure 4 Shape page (Body Gong)](images/en/gong.png)

Gong has one shape, so this page is for viewing only. The left shows the plate of the last key you hit; the middle compares the sizes by key, all to the same scale.

### With Comb

![Figure 5 Shape page (Body Comb, Shape Grand)](images/en/comb.png)

This page is for viewing only with Comb too. It shows the comb from above, with the last tooth you played in colour. The weights at the tips grow as you raise Morph. Below are the overtone ratios of that tooth and the name of the box.

### With Rebar

![Figure 6 Shape page (Body Rebar, Shape 19 rods)](images/en/rebar.png)

This page is for viewing only with Rebar too. It shows the bundle with the number of rods you chose, at the length of the last key you hit. S is where the hammer lands, and the orange rings are the ties.

### With Spring

![Figure 7 Shape page (Body Spring, Shape Medium)](images/en/spring.png)

This page is for viewing only with Spring too. It shows the spring fixed at both ends and the steel sheet below it. S is where it is struck; L and R are the two ends where the sound is picked up. As you raise Morph, the sheet becomes clearer and L and R fade. With Scrape, S becomes an arrow showing the direction of the rod. The dimensions for the last key you hit are shown below.

## 6. Modulation page

![Figure 8 Modulation page (factory preset "Drum - Snare")](images/en/modulation.png)

The upper row (Morph modulation) bends the plate on each note, separately for each note. This is added to the bending set by Morph and the mod wheel. The lower row is described in the "Drum, release, pitch bend, mallet lows, pin noise and scrape" section below.

| Name | What it does |
|---|---|
| Env amount | How much the envelope bends the plate (−1 to 1) |
| Env attack | Time to rise from 0 to the maximum (0 to 2 s) |
| Env decay | Time to fall from the maximum back to 0 (0.05 to 10 s). At the far right, Hold, it does not fall back |
| LFO rate | Speed of the wobble (0.05 to 10 Hz) |
| LFO depth | Depth of the wobble (0 to 0.5) |

- Playing a sounding note again restarts the envelope and the LFO.
- With Rebar the LFO keeps shaking the bundle, so when you release the key (or the sustain pedal) Morph stops moving within about 0.3 s. Otherwise the sound would never end.

### Drum, release, pitch bend, mallet lows, pin noise and scrape

| Name | What it does |
|---|---|
| Tension bend | How far the pitch rises right after a hit on the Drum (0 to 7 semitones at velocity 1). Off: no effect |
| Air | How much the air around the Drum affects it (0 to 1). Off: no effect |
| Kettle | Air inside a closed Drum shell (0 to 1; 1 is a 10 cm deep shell, higher is shallower). Off: no effect |
| Shell | How much the Drum shell rings (0 to 1). Off: no effect |
| Shell tune | Pitch of the shell resonances (−12 to +12 semitones) |
| Snare | Snare wires under the Drum (0 to 1, the weight of the wires). Off: no effect |
| Release mute | Stops the ring when the key is released, like a hand on the plate. The value is the time it takes to die away (about 0.1 s at 1). Off: it keeps ringing as before |
| Bend range | Pitch range of the pitch bend wheel at its ends (0 to 24 semitones, ±2 at first). Off (0): no effect |
| Low bright | Brightness of notes below C4. Turning it up shortens the time the mallet touches the plate on low notes. Off: as before |
| Pin noise | Level of the tick when a Comb pin touches a tooth (0 to 1). Off: silent |
| Scrape | Drags a rod along the Spring instead of striking it. The value is the time from end to end (0.12 to 3 s). Off: strike |

- **Tension bend:** a drumhead stretches more the harder it is hit, so its tension and pitch rise. As the vibration dies away the pitch falls back to the key, so each hit swoops down.
  - The rise grows with the square of the velocity (a quarter at velocity 0.5).
  - Higher notes die away sooner, so they also fall back sooner.
  - It works only on the Drum (otherwise it is greyed out).
- **Air:** a drumhead is so light that it carries the air around it along, and it also loses energy by sending sound out. Air approximates this.
  - The weight of the air lowers each mode a little (by a different amount per mode, so the overtones shift) and shortens the ring. At 1 the head is about as light as a thin plastic head.
  - Ring length (C4, time to fall 40 dB): about 2.8 s with Air Off, 1.1 to 1.8 s at 0.5, 0.8 to 1.6 s at 1 (shorter at lower Morph).
  - The lowest mode stays tuned to the key. The energy lost by sending sound out is set to 1/10 of the computed value. At the full value this mode died almost at once and you mainly heard the second mode (9 to 11 semitones up), so the pitch did not match the key.
  - Limits of the approximation: the head is treated as set in a large wall, radiating from both sides (no shell). The 1/10 above was chosen by ear and has no physical basis. The way modes affect each other through the air is left out.
  - It works only on the Drum (otherwise it is greyed out).
- **Kettle:** treats the back of the head as closed by a shell (like a timpani kettle) and adds the spring of the air inside.
  - When the head squeezes the air inside, the air pushes back, so modes that move the whole head the same way (the centre going up and down) rise in pitch. Modes whose halves move in opposite directions do not change the volume, so they stay put.
  - At Kettle 1 the lowest mode rises about 1.3 to 1.4 times (5 to 6 semitones). It is then re-tuned to the key, so the other modes move closer to it and the overtones change (ratio of the second mode at Morph 1: 1.58 with Off, 1.14 at Kettle 1).
  - It can be used together with Air (air outside and inside the head).
  - Limits of the approximation: the pressure inside the shell is taken as the same everywhere (no resonances of the air inside). A shell stops sound from the back of the head, but Air still radiates from both sides.
  - It works only on the Drum (otherwise it is greyed out).
- **Shell and Shell tune:** add the ring of the shell itself (a wooden or metal tube).
  - The head pumping the air inside (the part where the whole head moves the same way) drives three shell resonances (about 0.75, 1.6 and 2.7 times the key). They follow the key, and Shell tune moves all three together.
  - At Shell 1 the shell is about −9 to +4 dB relative to the head (depending on Shell tune, Morph and mallet).
  - It works even with Kettle Off.
  - Limits of the approximation: the pitches and ring times of the shell resonances are fixed choices, not computed from a shell size or material. Nothing feeds back from the shell to the head.
  - It works only on the Drum (otherwise it is greyed out).
- **Snare:** stretches snare wires under the head.
  - The wires are pressed lightly against the head. Hit hard, and they leave the head and slap back, adding a buzz. Soft hits barely rattle (at C4 the buzz starts around velocity 0.3).
  - The wires are five points on a straight line through the centre of the head. On a drawn outline the points follow the outline.
  - The value is the weight of the wires. It is taken when the key is played and does not change sounding notes.
  - Limits of the approximation: on a real snare the wires touch the bottom head; here they touch the single head directly. The buzz is the difference between the speeds of the wires and the head, added to the output.
  - It works only on the Drum (otherwise it is greyed out).
- **Release mute:** works on every body. Notes can ring only while the key is held. While the sustain pedal is down, releasing the key does not stop them. The steel sheet of Spring is shared by all notes, so it stops only when no key is held.
- **Bend range:** works on every body. It moves the pitch of all sounding notes, including released ones that are still ringing. It is saved in presets.
- **Low bright:** works on every body except Gong, Comb, Rebar and Spring. The effect grows as you go down from C4; notes from C4 up do not change. The level is kept about the same. With mallets that are already hard, such as Metal, the change is smaller. It takes effect from the next note you strike.
- **Pin noise:** works only on Comb (otherwise it is greyed out). To leave time between the pin touching the tooth and letting it go, notes sound 0.01 s after the key unless it is Off. It takes effect from the next note you play.
- **Scrape:** works only on Spring (otherwise it is greyed out). The rod taps the spring lightly each time it passes a coil. If you release the key on the way, the scraping stops there (it goes on while the sustain pedal is down). It takes effect from the next note you play.

## 7. Position page

Moves where the plate is struck and where the sound is picked up (Figure 1).

- **S (strike):** where the mallet hits.
- **L, R (pickups):** where the left and right channels pick up the sound.

Drag the markers on the plate, or use the knobs on the right (X and Y, in cm). Double-click a marker to return it to its starting position. Changes also act on sounding notes.

The plate shows the current shape seen from above, coloured by height (blue is low, orange is high).

- The colour range is fixed at a 15 mm rise. At Morph 0 the plate is a single flat colour; as Morph goes up, the colour differences and contour lines (every 1.5 mm) increase.
- The mod wheel and channel aftertouch are included (polyphonic aftertouch is not). The envelope and LFO from the Modulation page are not, because they differ from note to note.
- The surface name and the amount of bending are shown below the plate. With Edge set to Clamped, "Clamped" is added. Drum shows a flat plate, with "(tension)" after the amount.

- **Pickup:** Auto uses the default pickups. Manual uses the L and R points. Moving L or R while in Auto switches to Manual.
- When the Plate or Drum Custom shape has a different outline, the points follow the outline.
- With Edge set to Clamped, and with Drum, the edge hardly moves, so a strike point or a (Manual) pickup near the edge gives a quieter sound (on a free plate it is the opposite: the edge moves the most). A warning appears on the right when a point is close to the clamped edge: "quieter" below about −9 dB of the default point, "almost no sound" below about −18 dB.
- With Edge set to Clamped, and with Drum, the edge is drawn as a thick frame. The Auto pickups switch to points chosen for the clamped plate.

**Bars and rods (Bar, Rod)**

When Body is Bar or Rod, the page draws the bar or rod instead of the plate (Figure 9). Bar is seen from the side (thickness exaggerated three times), and its undercut follows Morph. Rod is seen from above at an angle.

- The strike and pickup points are fixed and cannot be moved (dragging, the knobs and Pickup have no effect).
- The pickups L and R are at the two ends of the rod (except Wire L, at 0.175 of the length). With Shape Custom the drawn shape is shown and the points are the same as on Straight. Each pickup senses the vibration in a direction chosen per shape so that every mode is picked up well.

![Figure 9 Position page (Body Rod, Shape Triangle)](images/en/rod.png)

**Gong**

When Body is Gong, the page shows the plate from the front with the strike point (S) and the pickups (L and R, two each). They are fixed and cannot be moved.

**Music box (Comb)**

When Body is Comb, the page shows one tooth. It is plucked at the tip (S), which cannot be moved. The weight at the tip grows as you raise Morph.

**Bundle of rebar (Rebar)**

When Body is Rebar, the page shows the bundle and the point where the hammer lands (S). It hits a rod in the top row from above, and two points a little way off pick up the sound. They cannot be moved.

**Coil spring (Spring)**

When Body is Spring, the page shows the spring, the point where it is struck (S, near one end) and the two ends where the sound is picked up (L, R). They cannot be moved.

## 8. Arp page (arpeggiator)

![Figure 10 Arp page](images/en/arp.png)

Plays the chord you hold as a pattern of single notes. Turn it on with **Arp** at the top left. The **Arp** page tab is orange while it is on. It works with every Body.

| Control | What it does |
|---|---|
| **Mode** | Order of the notes: Up, Down, Up/Down, Played (the order you pressed them), Random, or Chord (all of them on every step) |
| **Range** | How many octaves the pattern climbs |
| **Rate** | Length of one step (T = triplet) |
| **Latch** | Keeps playing after you let go. The next chord replaces it |
| **Length** | Number of steps before the pattern repeats (1–32) |
| **Swing** | Delays every second step |
| **Tempo** | Tempo. In a DAW, BZ-16 follows the DAW's tempo and this knob is not used |

### Drawing the steps

Draw in the four lanes with the mouse.

| Lane | What it sets |
|---|---|
| **VEL** | How hard the note is played, multiplied by the velocity of the held key |
| **GATE** | How long the note is. At the very top it becomes a Tie, joined to the next step (a repeated note is not struck again) |
| **OCT** | Octave up or down (-2 to +2) |
| **STEP** | Play or rest |

- Click a step number to end the pattern there.
- Double-click in VEL, GATE or OCT to reset one step.
- **Reset Steps** resets every step.

### Good to know

- **You hear GATE on sounds that stop when the key is released.** Most BZ-16 sounds keep ringing after release. Turn up **Release mute** on the Modulation page to make the notes stop at the gate length.
- While your DAW plays, the pattern keeps to the beat of the song. When it is stopped, and in the Standalone version, the pattern starts the moment you play.
- While the arpeggiator is on, the sustain pedal does not hold notes; it keeps the keys you let go in the pattern.
- While it is on, polyphonic aftertouch from the hardest-pressed key acts on all notes.
- **Tempo** also drives Delay Sync in the Standalone version.
- Fast patterns with Gong can make the sound drop out (chapter 13). Use a slower Rate or hold fewer keys.
- The settings and the pattern are saved in presets and projects.
- Twelve factory presets use the arpeggiator. Their names start with "Arp". Just hold some keys to hear a phrase (chapter 12).

## 9. Scope page

![Figure 11 Scope page](images/en/scope.png)

Shows the output waveform (top) and spectrum (bottom), averaged over the left and right channels.

- **2D / 3D:** 3D shows the last three seconds of the waveform (left) and the spectrum (right) in depth, with the newest in front. You can see the order in which the overtones fade, and how they move with Morph. The choice is saved with the project.
- **Span:** the length of waveform shown. Auto (2 cycles) estimates the period of the sound and shows two cycles. The partials of a metal plate are not whole-number multiples, so the period sometimes cannot be found; then 10 ms is shown. You can also choose 2 to 50 ms.
- **Normalize:** scales the waveform to the full height (the factor is shown at the top right).
- **Freeze:** stops the display.
- In 2D, hover over the spectrum to see the frequency, note name, deviation in cents and level (dB) of the nearest peak. Use it to see the order of the modes.
- The display is computed only while the Scope page is open.

![Figure 12 Scope page (3D)](images/en/scope3d.png)

### Mini Scope

- **Mini Scope** in the top row shows a small waveform and spectrum at the bottom (above the keyboard) on every page. Span is Auto and Normalize is on.
- Showing it makes the window taller. It is shown at first, and the setting is saved with the project.
- It is hidden while the Scope page is open, and the Scope page uses the space.

## 10. Effects page

![Figure 13 Effects page (Drive and Reverb on)](images/en/effects.png)

Effects on the output. They follow Volume and run from left to right (Drive → Chorus → Flanger → Delay → Reverb). The check box next to each name turns that effect on or off. An effect that is off is not computed, so it adds no CPU load. Switching an effect on or off crossfades briefly, so there is no click.

- **FX:** turns all effects on or off at once, for comparing the sound with and without them. FX is not saved in presets.
- The knobs of an effect that is off are greyed out.

### Drive

Distorts the sound. The loud start of a hit is squashed and the quiet ringing is brought up, so the sound becomes rough and rings longer.

- **Drive:** amount of distortion (0 to 48 dB). Higher values sound harder and rougher.
- **Tone:** cuts the highs of the distorted sound. Lower values sound duller.
- **Level:** level of the distorted sound.
- **Mix:** how much distorted sound to mix in. At 100% you hear only the distorted sound. Lower values keep the sharp attack of the original.

Drive comes after Volume, so louder sounds distort more, and both Volume and velocity change the distortion. To change only the loudness, use Level (with Mix at 100%). Raising Drive hardly changes the peaks, but it sounds louder because the ringing is brought up.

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

The notches remove part of the sound, so the level drops. Auto Gain makes up most of the drop, but since it matches the louder parts, the sound may still be slightly quieter in the notches.

### Delay

Repeats the sound after a delay.

- **Time:** delay time (1–2000 ms), used when Sync is Off.
- **Feedback:** how much is repeated.
- **Tone:** cuts the highs of the repeats. Lower values make each repeat duller.
- **Mix:** how much delayed sound to mix in.
- **Sync:** delay length in beats of the DAW tempo. D is dotted and T is triplet. If the tempo is unknown (as in the Standalone version), Tempo on the Arp page is used (120 at first).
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

## 11. Playing

### On-screen keyboard (Mini Keyboard)

- **Mini Keyboard** in the top row shows or hides the keyboard at the bottom. Hiding it makes the window shorter.
- It starts shown in the Standalone version and hidden in the VST3 version. The setting is saved with the project.
- The keyboard covers C1 to C8 (every note from C-1 to G9 plays over MIDI). Where you click sets the velocity (lower is stronger).
- **Bend / Wheel / Press:** vertical sliders on the screen that stand in for the pitch bend wheel (it springs back to the centre), the mod wheel and aftertouch.

### Computer keyboard

While the BZ-16 window is selected, your computer keyboard plays too, even with the on-screen keyboard hidden. The velocity is always the same.

| Key | C | C♯ | D | D♯ | E | F | F♯ | G | G♯ | A | A♯ | B | C | C♯ | D | D♯ | E |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Lower rows (from C4) | Z | S | X | D | C | V | G | B | H | N | J | M | , | L | . | ; | / |
| Upper rows (from C5) | Q | 2 | W | 3 | E | R | 5 | T | 6 | Y | 7 | U | I | 9 | O | 0 | P |

- **PC Key**, to the left of the on-screen keyboard, sets the note of the Z key from C1 to C7. The Left and Right arrow keys also move it by an octave, even while the keyboard is hidden. The setting is saved with the project.
- If the keys do not play, click the on-screen keyboard first.
- If a key clashes with a shortcut of your DAW, click the DAW window before pressing it.

### MIDI

| Input | What it does |
|---|---|
| Notes (0–127) | Pitch. Velocity sets how hard the mallet strikes |
| Mod wheel (CC1) | Moves Morph from the knob value up to 1 |
| Pitch bend | Moves the pitch up and down. The range is Bend range on the Modulation page (±2 semitones at first) |
| Sustain pedal (CC64) | Treats notes released while the pedal is down as held until you lift it (Release mute does not start) |
| Aftertouch (channel and poly) | Moves Morph from its current value towards 1 while you press into the key (the same direction as the mod wheel). With polyphonic aftertouch, only the pressed key |

Up to 16 notes can sound at once (4 with Gong, 64 teeth with Comb, 1 bundle with Rebar, 8 with Spring). Beyond that, the oldest note is stopped.

## 12. Presets

### Factory presets

Select them with "Factory..." in the top row. They also appear in your DAW's program list. The first part of the name is the category:

- **Mallet:** struck sounds.
- **Morph:** sounds whose shape changes as they play, through Morph or Modulation. With Pressure Gong, hold a key and press harder (aftertouch), or raise the modulation wheel, to bend the plate.
- **Bar, Rod:** bars and rods (Marimba Bar, Xylophone, Glockenspiel, Tuning Fork, Triangle, Clock Coil and others). Deep Marimba suits the low keys and Glockenspiel the high keys. Muted Triangle stops when you release the key.
- **Drum:** Drum sounds, using Tension bend, Air, Kettle, Shell, Snare and Release mute (Timpani, Wood Tom, Snare, Conga and others).

- **Gong:** gongs. Hit Great Gong hard on the low keys (around C2). Slow Bloom breaks up over about two seconds after the hit. Dark Plate breaks up when you use the mod wheel or aftertouch. Choked Gong suits the high keys (C5 and up) and stops when you release the key.
- **Comb:** music boxes, from a tiny hand crank (Hand Crank, Tabletop Crank) to a wooden case (Wooden Music Box), a large cabinet (Grand Music Box) and two combs (Twin Combs). Felt Teeth is a soft sound, with the teeth tapped with felt.
- **Rebar:** bundles of steel rods, best from about C2 to C5. Loose Bundle is 19 loosely tied rods, Tied Tight the same bundle tied hard, Seven Rods has 7 rods, and Rubber Thud uses a rubber hammer. Hold to Shake keeps shaking the bundle while you hold the key. Choked Hits stops when you release the key.
- **Scrap:** the sound of hitting scrap metal, distorted with Drive. The sources are Rebar, Rod, Gong, Plate and Spring. Hold the key for Grinder and Dragged Coil.
- **Spring:** coil springs. Pshew is a small spring through a contact microphone, Reverb Tank a spring fixed to a steel sheet, Heavy Coil a thick, heavy spring, and Felt Thump a low, soft sound struck with felt. Long Scrape drags a rod along the spring while you hold the key.
- **Arp:** sounds that use the arpeggiator (chapter 8). The pattern runs while you hold the keys.
  - Hold a chord: Marimba Steps, Xylophone Run, Music Box Waltz, Spring Signals and Bending Plates (around C4), Carousel (around C3) and Glass Rain (around C5).
  - Hold a few keys: Tom Cycle (three or four around C3, played in the order you press them) and Slow Gongs (two or three around C3; the harder you play, the more they break up).
  - Hold one key: Snare March (around C4), Triangle Groove (around C5) and Factory Line (around C3).

### Saving and loading

- "Save..." saves all parameters and the drawn shape (height and outline) in one file (.bz16; the contents are JSON text). Load... also reads the older .json files.
- The effect settings (chapter 10) are saved too. The FX switch is not.
- "Load..." loads one. Files saved by older versions can be loaded too. Settings missing from the file keep their current values, except the strike and pickup positions and the mallet type, which return to their defaults, Edge, which becomes Free, and the effects and the arpeggiator, which are turned off. Among the factory presets, only those whose names start with "Scrap" (scrap metal distorted with Drive) and some of the "Arp" ones use the effects. The single Surface choice of earlier versions is converted to Body and Shape (Drumhead becomes Drum, with Drum Shape set to Custom if an outline was drawn). Projects are converted the same way.
- The Bow and Feedback exciters of earlier versions have been removed. Files and projects that used them still load, but play with the mallet.
- The default folder is "Documents\\Etudes ouvertes\\BZ-16\\Presets". BZ-16 remembers the last folder you used. "Open" in the About window opens this folder.

## 13. Requirements and performance

### Requirements

- Windows 10 / 11 (64-bit)
- A CPU with AVX2. Roughly, that is Intel Core from the 4th generation (Haswell, 2013) on, and most AMD CPUs from 2015 on. Some Pentium and Celeron models of the same years do not have it.
  - Without AVX2, the Standalone version shows a message and closes, and your DAW cannot load the VST3 version (it stays silent, but your DAW does not crash).
- A DAW that hosts VST3 plug-ins. Without a DAW, you can play the Standalone version.

### CPU load

- With 16 notes sounding at once, the CPU load is about 6–13% of one core (measured on a Ryzen 9 8940HX). Drum with Air, Kettle, Shell and Snare all in use reaches about 30%. All five effects together add about 2% (Drive about 1%).
- Gong is heavier than the other bodies: 4 gongs at once take about 20–30% of one core (this depends on the state of the computer). With Morph at 0 it drops to about 5%.
- Comb is light: 64 teeth at once take about 1–4% of one core.
- Rebar takes about 15% of one core for its one bundle, and about 30% when you hit different keys in quick succession.
- Spring takes about 5–6% of one core with 8 notes at once.
- **With Gong, quickly repeating chords of four different keys can make the sound drop out.** Each new key has to prepare a new plate while the one it replaces is faded out. If this happens, repeat the same key (it stays one plate), use fewer keys, or raise the buffer size in your DAW.
- Internally, BZ-16 runs at twice your DAW's sample rate (Gong, Rebar and Spring at the DAW's rate or lower, Comb at the DAW's rate).
- The drawn shape is computed on a separate thread, so the sound does not stop during the calculation.
