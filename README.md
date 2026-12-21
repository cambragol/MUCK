# M.U.C.K., the Modernized Universal Creation Kit

![The welcome screen: Vault Boy with a hog's head, and a thumbs up](docs/hoglord/welcome.png)

M.U.C.K. is a creation kit for Fallout 2: a map editor with the tools I use to make my Fallout 2 mod's maps, art, critters and world. It is its own project now, built on [gecko](https://github.com/JanSimek/gecko), Jan Simek's Fallout 2 map editor. This page covers what M.U.C.K. adds; for the editor it is built on (its controls, its tools, how it is built) see [gecko's own README](https://github.com/JanSimek/gecko#readme).

The name is Golbolco's: he came up with it, and he has advised on the tools M.U.C.K. adds. Thank you, Golbolco. His channel: [youtube.com/@golbolco](https://www.youtube.com/@golbolco).

M.U.C.K. was called the HogLord Build of Gecko until December 2026. Its repository moved with the name, from `HogLord69/gecko` to [HogLord69/MUCK](https://github.com/HogLord69/MUCK); the old address still leads here.

The program is `MUCK.exe`. It keeps gecko's own folders, so an update keeps your settings: its settings and stamps live where gecko keeps them (`%LOCALAPPDATA%\gecko\gecko`).

## Download

Download **[Install-MUCK.bat](https://github.com/HogLord69/MUCK/releases/latest/download/Install-MUCK.bat)** into the folder you want M.U.C.K. in, and double-click it. It downloads the latest release (about 5 GB), checks every part, unpacks it into a `MUCK` folder, puts a shortcut on the desktop and opens it. There is nothing to set up: its own Python, Blender and compilers are in it, and so are the maps and art of Fallout 2 with the Restoration Project, Fallout 1, Sonora, Nevada, Nevada Mod (Extended), Olympus 2207, Resurrection and Story of the Jackal. Windows may warn about a file from the internet: **More info**, then **Run anyway**. If it is stopped, run it again and it carries on.

**To update**, close M.U.C.K. and double-click `Update MUCK.bat` in its folder: only the parts that changed are downloaded, and your own mod, maps and settings stay as they are.

The games are there as assets for making maps, not to play: Fallout 1 and 2 are without their scripts, dialogue, sound, movies and programs. **Play** starts a map in your own Fallout 2, which M.U.C.K. finds by itself where Steam or GOG put it.

By hand: every zip on the [releases page](https://github.com/HogLord69/MUCK/releases/latest) unpacks into the same `MUCK` folder; then open `MUCK.exe`. `MUCK-windows-x64.zip` alone is the program without the games: on first launch it asks for your Fallout 2 folder (the one with `master.dat` in it).

Besides the editor (`gecko`), the build produces `gecko-cli`, a headless tool that analyses,
renders and generates maps (`gecko-cli --help`), and `gecko-mcp`, an MCP server exposing the
same tools to AI agents (`-DGECK_BUILD_CLI=OFF` / `-DGECK_BUILD_MCP=OFF` skip them). The Luau
scripting runtime behind map generation, fills and stamps is optional: configure with
`-DGECK_ENABLE_SCRIPTING=ON` (it downloads Luau).

### Linux

In **File > Preferences** list one game at a time. Each game numbers its art and objects in its own lists, so with two games listed the top one's lists win and the other's maps show the wrong pieces. To use another game's pieces, see the next section.

## What M.U.C.K. adds

### Pieces from other games

![The object palette showing Fallout: Sonora's scenery that Fallout 2 doesn't have](docs/hoglord/game-list.png)

The object palette has a **Game** list. Pick another game and the palette shows its pieces, read from that game's own files and kept apart from your game's data. **Only pieces Fallout 2 doesn't have** (on at first) leaves out the Fallout 2 pieces every total conversion carries, judged by the picture: of Fallout: Sonora's 2,377 scenery pieces it shows the 1,675 that are its own.

Drop one on the map and it is brought into your mod first, with new numbers, so it works in your game and shows at once; **Tools > Apply New Art** puts it in the game. Dropping it again uses the same copy. Critters, scenery, walls, misc pieces and items that have no inventory picture (desks, lockers, chests, keys) come across. A critter brings its whole sprite, every animation and its dead poses; its AI is matched by name to your game's packet of that name (one your game has none of fights as Tough Citizen, and M.U.C.K. says so), and its talking head stays behind. A critter drawn with the base game's own sprite keeps it, and nothing is copied. Weapons, armor, ammo and drugs are refused with the reason: their other numbers (ammo, inventory picture) would point at the wrong things. A piece's script stays behind, since its number means another script in your game.

**Custom**, right after your own game in the Game list, shows only your mod's own pieces: the ones made with the Tools menu and the ones brought in from other games, once **Tools > Apply New Art** has put them in. The base game's pieces, even ones your mod changed, are left out.

**File > Browse Maps** has the same Game list: pick a game to look through its maps, thumbnails and preview drawn with its own data. They are looked at, not opened, since their object numbers mean other pieces in your game; to work on one, start M.U.C.K. on that game with `python foc.py browse`.

It works with the [map workflow](#the-map-workflow) that comes with M.U.C.K. The full download has eight games in the list from the start; for any other, or with the program alone, double-click `Set up other games.bat` beside `MUCK.exe` and give it the folders of the games you have. It finds the best-known total conversions by itself, and takes any other Fallout-engine game or mod (Et Tu, say) by its folder. M.U.C.K. finds the `workflow` folder by itself when it sits beside `MUCK.exe`, as it does in the release zip (or set it in **File > Preferences > Mod Tools**).

### Stamps that come with it

![The Pattern Library with "Came with M.U.C.K.": Fallout 2's adobe buildings](docs/hoglord/pattern-library.png)

With a map open, **Edit > Stamp Pattern** lists the stamps that come with M.U.C.K. under your own, as **Came with M.U.C.K.** (it opens there until you have stamps of your own; a folder's subfolders show as tiles, double-click one to open it): 1,567 buildings, graveyards, junkyards and ruins cut from Fallout 1, Fallout 2, Sonora, Nevada, Resurrection and Olympus, and **HogLord Props**, 21 props of my own. Every game's folder is laid out the same way: Buildings by what they are built from (Adobe, Brick & Concrete, Wood & Scrap, ...), Graveyards, Junkyards and Ruins; stamps are named after the map they came from ("Arroyo Village #2"). Nothing has to be copied anywhere. **Fallout 2** and **HogLord Props** stamp as they are. The credits are in [`resources/stamps/README.md`](resources/stamps/README.md).

![Fallout: Sonora's brick and concrete buildings, drawn with Sonora's own data](docs/hoglord/stamps-other-game.png)

A stamp holds its game's object numbers, not pictures, so a stamp cut from another game draws the wrong pieces in yours. With the [map workflow](#the-map-workflow) set up for that game, its folder is drawn with the game's own data, and picking a stamp converts it first: a copy goes into your stamps (**Custom > From Fallout Sonora**), each piece is matched to one your game has or brought into your mod with new numbers, and each floor tile is matched or brought into a spare tile slot (when those run out, the closest-looking tile is used). It then stamps the same as in its own game; **Tools > Apply New Art** puts the new pieces in the game, and until then M.U.C.K. shows them anyway, after a restart too. Without the map workflow, another game's folder lists its stamps by name only, and picking one asks first: as it is, a stamp is only right in the game it was cut from.

### New scenery from a picture

The **Tools** menu makes new art for your mod with the [map workflow](#the-map-workflow)'s tools, which gecko finds beside `MUCK.exe`.

![Add Scenery from Picture: a film projector render, previewed beside the player on the hex grid](docs/hoglord/add-scenery.png)

**Tools > Add Scenery from Picture** turns a render or photo into a new scenery piece: cut out, shaded like Fallout 2's pre-rendered art and put in the game's palette, with its own art, proto, name and examine text. The preview stands it on the hex grid beside the player, for scale; a click on the picture picks the point it stands on. On the map's right-click menu, **Mirrored Copy**, **Bigger or Smaller Copy** and **Name and Examine Text** work on the one selected piece.

### Buildings cut into walls

![Cut Building into Walls: a house render with the foot of its walls marked, and where it is cut](docs/hoglord/cut-building.png)

**Tools > Cut Building into Walls** cuts a building rendered with the Fallout camera into wall pieces, one per hex, on the same screen columns as Fallout 2's own walls (32 and 16 pixels on a 14 degree wall, 16 on a 37 degree one). Click the foot of the walls; Shift-click the top of a wall, and the roof above it becomes roof tiles. A stamp lays the whole building down.

### Floor and roof tiles from a picture

**Tools > Make Tiles from Picture** turns a picture of a surface seen from straight above (a photo or a texture: dirt, floorboards, a tiled floor, shingles, a rug) into new floor or roof tiles. The picture is laid flat over a block of 1x1 to 4x4 squares at the game's angle and cut into one tile per square, and it is kept no brighter or more colourful than Fallout 2's own tiles (or keeps its own colours). **Turn** lays it at any angle: type the degrees, clockwise, or a minus number to turn it left. **Make the edges repeat** blends the edges of a picture that doesn't repeat by itself, and **Even out the light** takes out a photo's uneven lighting, so the block meets its next copy without a seam. The preview lays a patch of the tiles beside the player. A stamp lays an 8x8 patch of the block on the floor or the roof, and each patch snaps to the block's own grid on the map, so patches meet; a single tile paints straight from the tile palette.

Every new tile takes one line of `tiles.lst`, and the game reads a tile's number as 12 bits, so there are 4,096 lines in all and Fallout 2 with the Restoration Project uses 4,077. The free ones are the lines that only repeat another tile's picture and the 19 numbers past the list's end: about 320 for a new mod. The dialog says how many are left. On plain Fallout 2 (3,102 lines) only those 19 are used, since the Restoration Project fills the lines between: a mod made without it still draws right with it.

### Critters from a 3D model

![Make Critter from 3D Model: a model with its joints as dots to drag, and the preview standing and walking beside Fallout 2's own man](docs/hoglord/make-critter.png)

**Tools > Make Critter from 3D Model** turns a 3D model of a person (.glb, .gltf, .fbx, .obj, .dae or .blend, rigged or not) into a critter with every animation: standing, walking, running, each weapon and the deaths. A model with a rig of its own keeps its own weights; one without is bound by where each point is, and its joints are found from its shape, arms hanging or held out. The left pane has two tabs. **Shape** draws the body in 3D as it is fitted to the skeleton: **drag it** to turn it, and move a slider to reshape it at once, **Shoulders**, **Width**, **Chest**, **Waist**, **Belly**, **Arms**, **Head** and **Skin** (its skin's tone); **Strong** sets Fallout 2's tribal man's build and **As the Model Is** puts every slider back. **Joints** shows the model from the front and the side with every joint as a dot: **drag a dot** to where the joint really is, and the body is fitted to the joints as you left them (a left joint's twin on the right follows as its mirror; **Back to the Guess** undoes it). **Test** makes the real sprites from the sliders and the joints, standing in the six facings and walking, beside Fallout 2's own of its kind, at the height you set, so you see it before Make Critter builds every animation. A critter keeps its model's own proportions: the rigging's skeleton is set at the model's own joints and no bone is made longer or shorter. **Shoulders** sets how far apart they stand (Fallout 2's own man is broad, and a slim model may want 110 to 125%), and **Width** makes the whole body wider from side to side, trunk, arms and legs, with the shoulders and hips moved apart to match, while its depth and its head stay as they are. Both hold in every animation, the deaths included. **Chest** widens the chest at the armpits, **Waist** narrows or widens the waist, **Belly** brings a belly back toward a straight line from chest to groin, **Arms** makes the arms thicker or thinner, and **Head** sets the head's size within what its kind may have. Open hands are closed into fists, held as the rigging's own critters hold theirs, and an arm thinner than a person's is filled out to a person's build (a slim model's arms come out longer on the rigging, and would come out thinner too). **Colours** pulls its colours toward Fallout 2's own sprites: each colour keeps its hue, its lightest parts are brought down to the lightest of Fallout 2's own people and its darker parts kept, so at 100% it is no lighter than they are at their lightest and a person in white still reads lighter than one in black; skin is drawn in Fallout 2's own flesh colours, lighter or darker as **Skin** sets it. **Make Critter** builds it in a window of its own (about half an hour), then Apply New Art puts it in the game and the critter palette.

Everything it needs comes in the zip: the `critter_kit` folder beside `MUCK.exe` holds the rigging, its moves and weapons, and a copy of [Blender](https://www.blender.org) that does the rendering, so nothing has to be installed. It reads Fallout 2's own sprites from the working copy of the game, to time and colour the new critter by, and the critter comes with the special deaths as well as the ordinary ones. A build takes a few gigabytes of memory, so it starts a render only when there is room and waits when there is not.

### Talking heads from a 3D model

**Tools > Make Talking Head from 3D Model** turns a 3D model of a head or a bust (.glb, .gltf, .fbx, .obj, .dae or .blend: a picture-to-3D service's bust works well) into a Fallout 2 talking head: its three moods, good, neutral and bad, each with its blinks, glances and nods, the changes from one mood to another, and the nine mouths the game moves as a line is spoken. The **Face** tab shows the head from the front and the side with the points its face is rigged from as dots: its pupils, the corners and tops of its eyes, its brows, cheeks, the bottom of its nose, its lips and mouth corners, chin and crown, and, in the side view, the jaw's hinge, the neck's pivot, and the throat and the nape where its clothes begin. They are guessed from the model's shape; **drag a dot** to where that point is, and **Turn It** reads a model again a quarter round when it does not face you. **Test** rigs the face from the points and renders every frame (about three minutes); the head then plays on the right as the dialogue window shows it. The **Movement** tab shows its face blinking, glancing, angry, pleased, speaking and nodding, drawn in about twenty seconds. Its eyes are balls of their own behind lids that shut, and it turns on its neck while its clothes stay still. Tick **It wears glasses** and they keep their shape while the face moves behind them; **Eye patch** does the same for a patch and its straps, and the eye under it never blinks. What was found to hold still is shown in green. A slider says how far the mouth opens. The **Size and Place** tab shows the head in the game's own dialogue window, over a backdrop, at the size it will have: **drag it** to move it, **turn the mouse wheel** or use the sliders to size it. A model is cut off somewhere below its shoulders; where that edge shows in the window it is marked red, and **Fit**, which a new model starts at, finds the size that hides it. The game draws a head as its files have it, never larger or smaller, so after a change press Test. The **Teeth** tab shows the mouth close to, closed, smiling, and open on an "ah" and an "ee", drawn in about ten seconds: one slider moves the teeth forward and back behind the lips, another says how much of them an open mouth shows, and it is said in red when any come through the closed lips. The mouth is cut along the line between the lips, which is found on the model near the dots; here it is quick to see that it is. The **Look** tab turns its skin to painted clay, as Fallout's own heads were modelled, by as much as you like (none, very subtle, subtle, rough), with their hard lamp, and gives its eyes another colour, over pictures of its face, its eyes and the head in the game. Hair, clothes, glasses, war paint and stubble stay as they are. Tick **Gestures while it speaks** and the Test also makes what it does in a line: it nods, glances, smiles, shakes its head and blinks (three minutes more). The **Voice** tab takes lines of speech: **Add Line...** asks for a recording and the words it says, makes it the game's speech, and reads its lip-sync from the sound and the words ([Rhubarb Lip Sync](https://github.com/DanielSWolf/rhubarb-lip-sync)); Each sentence is given a gesture by what it says, and **Gestures...** changes them. **Play** plays the line on the head, with its sound. The gestures are seen in M.U.C.K.; the game as it is moves only the mouth, and the three files that hold them do it no harm until an engine reads them ([how](#the-gestures-files)). **Make Talking Head** puts the head's 16 files and its lines into your mod, and Apply New Art puts them in the game. A dialogue line plays its sound when its .msg names it in its middle field: `{100}{name}{What it says.}`.

![Its face in its animations, its glasses found and held still](docs/hoglord/talking-head-moves.png)

![A talking head in the game's dialogue window, at the size that hides where its model was cut off](docs/hoglord/talking-head-size.png)

![Its teeth set behind its lips: its mouth closed, smiling, and open](docs/hoglord/talking-head-teeth.png)

![Its skin turned to clay and its eyes green](docs/hoglord/talking-head-look.png)

The kit beside `MUCK.exe` carries everything it uses: Blender, Rhubarb Lip Sync and its models (MIT), the lip-sync step of Dwelt Vauller's [VOCK](https://github.com/dweltvauller/vock) (MIT), and TeamX's snd2acm, which makes the game's sound files (free for entertainment and evaluation, never for making money).

### Dialogue for any critter

**Right-click a critter > Dialogue...** opens its conversation on Fallout 2's own dialogue screen, drawn from the game's own art and font as the engine draws it: the talking head over its backdrop (or, for a critter with no head, the critter itself, as the game shows the speaker on the map), the NPC's reply, the player's numbered options. **Click an option** to follow it as the player would. The head moves with the talk as the engine moves it: an option can be good or bad, which moves its mood one step that way when it is picked, and a reply can move it too as it is said; options show their mood in the Empathy perk's colours, blue for good and red for bad. A reply can be voiced with one of the head's lines from Make Talking Head, and it is then spoken on the head's mouths. **Right-click an option** to change its words, where it goes (another reply, a new one, the end of the talk, a fight, the trade screen), its mood, whether a player of low Intelligence sees it, when it shows, and what it does; **double-click the reply** to change its words. The side panel picks the head and the backdrop (**Adjust Head...** beside the head makes one of your own larger or smaller, moves it in the window, holds its glasses still, sets its teeth, its clay and its eyes' colour, then renders it again so, about two and a half minutes, and keeps its old files), lists the replies, sets a reply's mood and voice (**Add Voice...** makes a recording of the reply the head's voiced line, its lip-sync and gestures with it, for any head of your mod's), and shows the options a player of low Intelligence sees. **Save** writes the conversation into the mod's dialogue file for the critter's script (a new one for a critter with none), keeping everything else in it as it was, makes the script and compiles it, and gives the critter that script on the map.

Some mods give people their scripts as the game runs, so the map shows none on them. If the mod's tools can tell who gets which script, the window opens that conversation, and saving it leaves the map alone. A conversation written by hand in a script (.ssl) opens for reading only: it plays as the others do, and right-clicking an option says when it shows and where it goes.

Everything it needs comes with M.U.C.K.: the map workflow carries the dialogue compiler (`tools/dlg.py`) and the script headers a conversation's script is made with (the Restoration Project's and sfall's, in `workflow/scripts_src`), and the release zip adds sfall's script compiler (`tools/sslc`) and a decoder for the game's speech. A conversation made in the editor runs on Fallout 2 as it is, with no sfall: its script calls only what the original game has. Killed by the player, the critter is counted among their kills and their reputation as Fallout 2's own people are; hurt, or caught picking a pocket twice, it holds a grudge.

### A world map from a picture

![A relief picture of West Texas, and the Fallout world map the Map Maker painted from it](docs/hoglord/map-maker.png)

**Tools > Make World Map from Picture** opens the Fallout Map Maker in a window of its own. Open any picture of a map (satellite and shaded-relief pictures work best): blue becomes water, a slider sets how much of the land is hills, and towns, craters, burns, meteor pits and the game's place circles with their names are set by clicking. The circles and names are drawn pixel for pixel as Fallout 2 draws them on its world map, or as Fallout 1's map has them. **Green is forest** paints a picture's forests as thick woods, living green or dead and grey. **Paint the map** takes about 20 seconds for a large one, and then it is brushed: **Shape** raises hills, flattens them, lays water and drains it (the ground is painted again, some seconds), and draws broken highways, dirt tracks, rivers and dry riverbeds; **Foliage** brushes on thick woods, dead trees, dry scrub, dead grass, burnt woods and dead orchards, a stroke taking the place of the foliage there or mixing with it, or fills the map by itself: scrub in the draws, trees under the hills, grass on the plains; **Colour** tints what it is brushed over, makes the ground red earth, salt, dunes, cracked mud, ash or glowing ground, and gives the whole map a look, such as Fallout 1's or a nuclear winter's. Each tab's **Rub out** takes away everything or only one kind, such as the dead grass, and leaves the rest. Most strokes show a second or two after they are made. Ctrl+Z and Ctrl+Y undo and redo, the mouse wheel zooms, dragging with the right button moves the map, `[` and `]` change the brush, and a project keeps every stroke; closing the window asks first when something is not saved. It saves the picture, and the game's own worldmap tiles (`WRLDMP00.FRM` onward, 350 by 300 each, in Fallout 2's 256 colours) into a folder you choose. It opens with the working copy of the game as its Fallout 2, and paints before any game is set up: Fallout 2's colours, circles and lettering and the world map of *Fallout: Sonora* that it takes its ruins, craters and grain from come with it.

### Town list labels

![Make Town Label: SAN ANTONIO set in Fallout 2's own letters, and shown in the town list between ARROYO and KLAMATH](docs/hoglord/town-label.png)

**Tools > Make Town Label** makes the label a new place shows in the world map's town list: an 82 by 18 picture in `art/intrface`, like Fallout 2's `wm_arroy.frm`. Type the place's name and it is set in letters cut from Fallout 2's own labels, each with its own fading edge and shadow, on Fallout 2's own blank plate. The letters are read from the game M.U.C.K. has open, so none of Fallout 2's art comes with M.U.C.K. A letter none of the chosen labels has is made from their own: C, U, Q and 0 from an O, D from an O with an upright side, J from a U, P, B and K from an R, F and L from an E, I from an upright, W and X from a V, and Z in an N's box. A letter no label of the size has or can make (an S in big letters, say) is taken from the nearest size and drawn at this one's height and breadth, so every letter from A to Z can be set in every size; of the digits, Fallout 2's labels give 0, 1, 3 and 5.

Fallout 2's labels come in four sizes: big (GECKO, MODOC), middle (ARROYO, NEW RENO), small (VAULT CITY, SAN FRANCISCO) and narrow (BROKEN HILLS). Left on Automatic, a name takes the largest size whose own letters set it, and only when none does, the size that borrows fewest. You can instead choose a size and up to three labels to take letters from first, any one letter's label, the gap between letters, the word space, a tilt of a pixel or a few (several of Fallout 2's labels slope), and a mirrored plate. The label is shown large and in the town list between Fallout 2's own. **Save Label** writes the FRM, into your mod's `mod/data/art/intrface` when there is one. To list it in the game, add it to the end of `art/intrface/intrface.lst` and set `townmap_label_art_idx` in the place's section of `data/city.txt` to its line in that list, counting from 0. `gecko-cli map town-label` makes one from the command line.

### Apply New Art

**Tools > Apply New Art** saves the map, closes M.U.C.K., deploys the mod in a window that numbers the steps, says FINISHED and closes itself, and opens M.U.C.K. again on the map. The steps run on their own, so closing the window early stops nothing. The window, with each step's own output left out:

```
Apply New Art
============================================
Waiting to go in:
  0x020009C4  sdaygl19  from Fallout: Sonora (0x02000944)

Waiting for M.U.C.K. (process 12345) to close...

--- Step 1 of 6: gen_ids.py

--- Step 2 of 6: deploy.py

--- Step 3 of 6: scenery_text.py --no-deploy

--- Step 4 of 6: deploy.py

--- Step 5 of 6: repack_art.py   (the slow one: it reads every map, about a minute)

--- Step 6 of 6: validate.py

============================================
  FINISHED
  The new pieces are in the palette (Scenery tab, or search for their names).
============================================

This window closes in 5 seconds.
```

### First-run setup that finds your game

![Preferences on first run, saying which buttons to press](docs/hoglord/first-run.png)

A Fallout 2 folder named only in the **Game Location** (the Play button's fields, under the data paths) is read as the game's data too. **Auto-Detect** finds Fallout 2 in every Steam library on any drive (`D:\SteamLibrary`) and reads the registry keys GOG and Steam write from their 32-bit installers. While no game is listed, Preferences says which buttons to press.

### Fallout 1 maps

![Fallout 1's Junktown entrance, drawn by M.U.C.K. from the game's own archives](docs/hoglord/fallout1-junktown.png)

Point it at a Fallout 1 install and open its maps: Fallout 1's archives (`MASTER.DAT`, `CRITTER.DAT`, with their LZSS packing) and its version-19 maps, ladders included, are read and saved. Above, Junktown's entrance drawn by `gecko-cli map render`.

### Copy, cut and paste

![A copied part of Arroyo's village following the cursor, ready to drop](docs/hoglord/copy-paste.png)

**Ctrl+C / Ctrl+X / Ctrl+V** copy, cut and paste map areas: floor and roof tiles and objects, onto another elevation or into another map. A ghost follows the cursor and each click drops a copy, until right-click or Esc.

### Right-click menu

![The map's right-click menu in Arroyo's village: Cut, Copy, the draw order, Put on Top and the copy entries](docs/hoglord/right-click-menu.png)

Right-click on the map for Cut / Copy / Paste and the draw order (Bring to Front, Bring Forward, Send Backward, Send to Back; also Home / PgUp / PgDn / End). **Put on Top** makes a piece on a table or shelf show on top of it in the game the way it does in the editor. With the map workflow's tools there are also **Mirrored Copy**, **Bigger or Smaller Copy** and **Name and Examine Text**.

## Getting Started

1. On first run MUCK opens its settings. Add your Fallout 2 data under **Fallout 2 Data Paths**:
   - **Add Path... → Add DAT File...** for `master.dat` and `critter.dat`.
   - **Add Folder...** for an unpacked `data` directory.
   - **Auto-Detect** to search for an existing installation.

   Change these paths later in **Preferences → General**.

2. (Optional) Extract data files using [dat-unpacker](https://github.com/falltergeist/dat-unpacker) with the `--transform` option to convert filenames to lowercase.

## Keyboard Shortcuts

The keys below are the defaults. Every command shortcut can be rebound in **Preferences → Keyboard Shortcuts**, and the status bar always shows the keys that act in the current mode.

Single-letter keys work while the map view has focus, so typing in a panel never triggers them. **Esc**, **Delete**, **Backspace** and **Space** belong to the editing tools and cannot be reassigned. On macOS, **Ctrl** below means **Cmd**.

> **Shift is modal.** It means three different things depending on what you are doing: hold **Shift** while placing a tile to paint on the **roof**, while clicking with tiles already selected to **range-select**, and while drawing an exit-grid edge to **snap to a clean angle**.

### Navigation

- **Right-click + drag**: Pan the view.
- **Mouse wheel**: Zoom in / out.
- **F**: Fit the whole map in the view.
- **Home**: Center the view on the player start position.
- **Ctrl+1 / Ctrl+2 / Ctrl+3**: Switch to elevation 1 / 2 / 3.
- **Window resize**: View adjusts automatically.

### Selection

- **Left-click**: Select the element under the cursor. Clicking the same spot again **cycles** through overlapping elements (roof tile → object → floor tile).
- **Right-click**: Cancel the active tool / placement mode (when no tool is active, right-click + drag pans).
- **S**: Switch to Select mode.
- **Esc**: Clear the selection (or exit the active placement / stamp tool).
- **Return**: Inspect the selection in the Selection panel.
- The **Selection** toolbar dropdown picks which layers participate: combine **Floor Tiles**, **Roof Tiles**, and **Objects** (all on = classic "All"), or switch to an exclusive tool (**Roof Tiles**, **Hexes**, **Scroll Blocker Rectangle**).

### Object Manipulation

- **R**: Rotate the selected object(s) - works on single or multiple selections.
- **Delete / Backspace**: Remove the selected object(s).
- **Ctrl+Shift+E**: Open the selected object's script source in the external editor.

### View and Layers

- **G**: Toggle the hex grid.
- **Ctrl+E**: Toggle the "Show Exit Grids" overlay.
- **Ctrl+Shift+M**: Open the World Map.
- **F5**: Save and play the current map in Fallout 2.
- The **View** menu (and matching toolbar buttons) toggle Objects, Critters, Walls, Roofs, Scroll Blockers, Wall Blockers, and Light Overlays (no default keys).

### Panels

- **Alt+1 ... Alt+6**: Map Info, Selection, Scripts, Tile Palette, Object Palette, File Browser.
- **Alt+`**: Log.
- Each key shows its panel, or brings it to the front when it is tabbed behind another. Pressing it again on a panel already in front hides it.

### File Commands

Save As, Close, Undo/Redo, Preferences and Quit follow each platform's own convention, so their keys differ between Windows, macOS and Linux (for example Redo is **Ctrl+Y** on Windows and **Ctrl+Shift+Z** on macOS and Linux; Quit has no key on Windows).

- **Ctrl+N**: New map.
- **Ctrl+O**: Open map.
- **Ctrl+B**: Browse maps as thumbnails.
- **Ctrl+S**: Save map.
- **Ctrl+Shift+S**: Save map as... (macOS, Linux).
- **Ctrl+W**: Close map.
- **Ctrl+Z**: Undo.
- **Ctrl+,**: Preferences (macOS).
- **Ctrl+Q**: Quit (macOS, Linux).

## Map Editing Tools

### Black Edge

![The Black Edge tool laying a black edge across Arroyo](docs/hoglord/black-edge.png)

The **Black Edge** tool lays Fallout 2's black map edge: click to start and at each corner, Space puts the black on the other side, and the last point, Enter or right-click finishes it.

### Add and Remove Blocker

![Wall blockers shown in green, with a row just dragged across the village](docs/hoglord/blockers.png)

**Add / Remove Blocker** places or removes wall blockers and scroll blockers: click a hex for one, or drag to stamp a path. Each object is also drawn at its own pixel offset, as the game draws it.

### Erase Floor and Erase Roof

![A path of floor erased across Arroyo, and part of a hut's roof, with the next roof square marked red](docs/hoglord/erase-tiles.png)

**Erase Floor / Erase Roof** (one toolbar button; its arrow picks the layer) empties the floor or the roof of a square: click one, or drag to erase a path, as one undo step. The square under the cursor is marked red, over the roofs too.

For a bigger area, select it and use **Edit > Erase Selected Floor** or **Edit > Erase Selected Roof**.

### Road, Spray and Eraser Brushes

One toolbar button; its arrow picks the brush. Each stroke is one undo step, and **[** and **]** change the brush's size while it is in use.

- **Road Brush** lays Fallout 2's road: drag, and every floor square the brush covers becomes road, with the asphalt meeting the dirt in Fallout 2's own edge, corner and bend tiles (road22 to road33, and road10, 13, 16 and 19 at the bends, the tiles Fallout 2's own maps lay there). Road already on the map is laid again where the new road meets it, so the two join, and a gap one square wide beside a stroke is filled, since no tile draws a road that narrow.

- **Spray** scatters the piece picked in the Object Palette around the cursor: each dab puts a few copies on random hexes within its spread, and a hex that already holds something is passed over, so it never stacks. **[** and **]** change the spread, **Shift+[** and **Shift+]** change how many each dab lays.

- **Eraser Brush** removes the objects under a round brush, marked red under the cursor. It takes only what is shown: hide walls, critters or the other layers in the View menu and it leaves them alone.

### Ground and Buildings from Fill Selection

**Edit > Fill Selection** runs a fill script over the selected area with a live preview, and a script can now ask for its own sliders and choices, shown in the dialog (a line `-- param: key | Label | min | max | default`, or `-- choice: key | Label | First; Second`, reaches the script as `args.key`).

Two fills use these controls:

- **Desert (generated)** lays Fallout 2's desert ground with its edge tiles blended the way its own maps blend them, smooth and rough in patches, and scatters trees, rocks, brush, grass, cactus and junk in clumps; sliders set how much of each.

- **Building** draws one of Fallout 2's own buildings over the selection, copied piece for piece from the map it stands in (wall pieces, blockers, doors and windows with their own art and facing, and its roof tile for tile): tents, plank shacks, brick, warehouses, fences, the military base and the vault, with several buildings of each.

  A larger selection stretches it by repeating a stretch of its own plain wall, so its doors, windows and corners come once and whole.

## Developer Tools

### Code Formatting

A pre-commit hook (`.githooks/pre-commit`) runs `git clang-format` on the lines each commit changes, with the repository's `.clang-format`.

Configuring with CMake installs it by setting `core.hooksPath` to `.githooks` (opt out with `-DGECK_INSTALL_GIT_HOOKS=OFF`). It needs `clang-format` 22 or newer and `git-clang-format` on `PATH`, and skips formatting with a warning without them.

### Running Tests

The test suite can be run through CTest from the build directory:

```bash
ctest --test-dir build --output-on-failure --timeout 600
```

### Selecting more than one thing

**Shift+click** adds what is under the cursor to the selection, and takes it out again if it is already selected; **Shift+drag** adds everything in the box. Ctrl+click and Ctrl+drag take things out; Alt+click and Alt+drag only add.

### Plain Fallout 2, Fallout 1 or the Restoration Project

M.U.C.K. and its tools work on plain Fallout 2, and on Fallout 2 with the [Restoration Project Unofficial](https://github.com/BGforgeNet/Fallout2_Restoration_Project). What can't work without it is its art. A map that uses its floor and roof tiles opens on plain Fallout 2 with those squares empty, as the game itself leaves them, and keeps their numbers, so they draw again where the Restoration Project is installed. A map that holds its own items or scenery can't be opened without it at all: a map file only says how long such an object's record is through the object's proto. Some of Fallout 2's own art shows as red "UNUSED ART" boxes, which is what plain Fallout 2 ships in the places the Restoration Project restores. M.U.C.K. says so once when such a map opens, and the Pattern Library marks stamps made with its pieces in orange and asks before placing one.

### Smaller changes

- New items hold what the game gives them: an ammo box has its rounds, a weapon its ammo, and a container is saved with room for its items. Ammo amounts are entered in rounds, as they are shown.
- A bag inside a critter's inventory loads instead of failing the map; an object whose art can't be found is skipped instead of stopping the map.
- The file browser's **Only the mod's own files** switch hides what the .dat archives provide, so the list is your mod's maps.
- A data path that can't be loaded is reported and skipped instead of closing M.U.C.K.
- `gecko-cli map strip-exit-grids --map maps\arvillag.map --out out.map --data "C:\Games\Fallout 2\master.dat"`.
- Only one copy runs at a time, and the settings are sturdier.

## The map workflow

[`workflow/`](workflow/README.md) holds the whole toolkit I use to make Fallout 2 maps with M.U.C.K.: browsing the original games and the total conversions and saving their buildings as stamps, converted to your mod's numbers; planning a site to scale; building and finishing a map the way Fallout 2 does; putting it in the game. It needs Fallout 2, and uses the Restoration Project Unofficial where it is installed. The release zip brings its own Python with the packages the tools need, and M.U.C.K. runs them with it: the Tools menu makes the working copy of Fallout 2 the first time it needs one, and `Set up other games.bat` adds the other games. Building M.U.C.K. yourself, install Python 3.10 or newer, open a terminal in `workflow`, run `python setup.py`, then `python foc.py`.

## Building

It builds exactly as gecko does: see [gecko's README](https://github.com/JanSimek/gecko#building-from-source). The pictures on this page are drawn by `qt_tests "[.readme]"` (see `tests/qt/test_readme_shots.cpp`).

### The gestures' files

For anyone whose engine could play them. A head made with gestures has `<head>na.frm`, `<head>ga.frm` and `<head>ba.frm` beside its sixteen files, for its neutral, good and bad moods. Each holds 308 frames: 28 whole heads (fourteen gestures, then the half of each, for the way in and out), their mouth closed; then eight pieces for each, its mouth in shapes 1 to 8 in the engine's order; then two for each, its eyes half shut and shut. A piece's x and y are its place on the whole head, and it replaces all that is under it. A voiced line has two lists beside its `.acm` and `.lip`: `<line>.act`, a row of `milliseconds gesture` for each change, and `<line>.lid`, `milliseconds 0`, `1` or `2` for eyes open, half shut or shut. So at any moment draw the gesture's whole head, the mouth's piece the `.lip` asks for over it, and the eyes' piece over that.

## Credits

- **gecko**, the editor M.U.C.K. is built on, is [Jan Simek's](https://github.com/JanSimek/gecko), under the Apache 2.0 licence ([LICENSE](LICENSE)). M.U.C.K.'s changes are under the same licence.
- **The name M.U.C.K.** is Golbolco's, who has also advised on its tools. Thank you, Golbolco: [youtube.com/@golbolco](https://www.youtube.com/@golbolco).
- **M.U.C.K.'s tools**, and the welcome screen's Vault Boy with a hog's head, are the HogLord's, Hogified Vault Boy made by Violator .
- **The Map Maker** paints with the world map of *Fallout: Sonora* (2020-2021), the work of Alexander "BLACK DESIGNER" Poshelyuzhin, Alexander "Red888guns" Berezin and their team, used with their permission. Credit them when you share a map made with it.
- **The stamps** carry the credits of the games they were cut from ([`resources/stamps/README.md`](resources/stamps/README.md)).
- **The road, spray and eraser brushes and the desert generator** follow Lucek's brushes and MapGen for the FOnline mapper ([FOffline/FOnline-rev412-engine-mods](https://github.com/FOffline/FOnline-rev412-engine-mods)), which their author made free to use. The road brush's rules are ported from them; the rest is written afresh.
- **Make Talking Head's lip-sync** is read by Daniel Wolf's [Rhubarb Lip Sync](https://github.com/DanielSWolf/rhubarb-lip-sync) (MIT), through the lip-sync step of Dwelt Vauller's [VOCK](https://github.com/dweltvauller/vock) (MIT).
- **The game's sound files** for a voiced line are made with snd2acm by ABel of TeamX, free for entertainment and evaluation and never for making money, as its notes say.
- **A conversation's script** is made with the script headers of the [Fallout 2 Restoration Project](https://github.com/BGforgeNet/Fallout2_Restoration_Project) (killap's, updated by BGforge, from Interplay's own) and of [sfall](https://github.com/sfall-team/sfall) (GPL-3.0), and compiled with sfall's script compiler, sslc (GPL-3.0; its source is in sfall's repository), which the release zip carries with its licence.
- **A voiced line is played** with the speech decoder of Alexander Batalov's [Fallout 2 Community Edition](https://github.com/alexbatalov/fallout2-ce), under its Sustainable Use License, which the release zip carries with it.
- **The 3D kit** beside `MUCK.exe` (Make Critter and Make Talking Head) carries [Blender](https://www.blender.org) by the Blender Foundation (GPL; its source is at blender.org), which does the rendering, and Arseny Kapoulkine's [meshoptimizer](https://github.com/zeux/meshoptimizer) (MIT), which reads packed .glb models.
- **The release zip** carries its own [Python](https://www.python.org), the Python Software Foundation's (PSF licence), to run the tools.
- **Fallout** and **Fallout 2** are Black Isle Studios' and Interplay's. Their assets are in the full download for making maps with, and neither game can be played from them.
- **The Restoration Project Unofficial** is killap's Fallout 2 Restoration Project, kept up by [BGforge](https://github.com/BGforgeNet/Fallout2_Restoration_Project).
- **Fallout: Sonora** (2020-2021): Alexander "BLACK DESIGNER" Poshelyuzhin (design, scripting, 3D, maps, text) and Alexander "Red888guns" Berezin (3D, critters, talking heads), with Osman "Wolfram" Adzhiusmanov, Grigory Sokolov, Denis "MASTER" Voloshin, Dmitry Kuznetsov, Foxx and Lexx. English localization by HogLord.
- **Fallout: Nevada** (2009-2015): Alexander "BLACK DESIGNER" Poshelyuzhin (lead: scripts, design, art, 3D), Denis "Master" Voloshin, Anton "SAMIRAKUS" Smirnov, Osman "Wolfram" Ajiusmanov, Alexey Osadchiy, X'IL, Pixote, Mr.Stalin, Dmitriy Yermak, Pyran and Foxx. English localization by HogLord.
- **Nevada Mod (Extended)**: Mr.Stalin, built on Fallout: Nevada (credit the Nevada team too).
- **Olympus 2207**: Nebesa Games, 2010-2015: Artem "Rainman" Samoilov, Alexander "Saur" Berezin, Sergey "Zoomer" Bokarev and Elena Samoilova; English translation by keyboard gecko. The Full Edition is Foxx's build.
- **Fallout 1.5: Resurrection**: the [Resurrection team](http://resurrection.cz/en).
- **Fallout: Story of the Jackal**: Foxx; text editing Rokoo; English localization HogLord; with materials by Mr.Stalin, .pixote., Josan12, Rainman, Red888Guns, BlackDesigner, burner1024, Goat_Boy, deadlus and others.
- **Fallout** is a trademark of Bethesda Softworks LLC.

Credit the games above when you share something made with their art.
