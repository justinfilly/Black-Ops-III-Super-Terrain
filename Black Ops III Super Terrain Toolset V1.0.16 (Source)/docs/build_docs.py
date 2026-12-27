# Writes the two guides as HTML. The setting tables come from ref.json, dumped from the plugin's own code.
import html, json, os, sys
here = sys.argv[1]; ref = json.load(open(sys.argv[2], encoding="utf-8"))
E = html.escape
def num(x): return f"{x:g}"
CSS = """
@page{size:Letter;margin:17mm 16mm 16mm}
*{box-sizing:border-box}body{font:10.3pt/1.48 'Segoe UI',Arial,sans-serif;color:#1d2329;margin:0}
h1{font-size:27pt;line-height:1.12;margin:0 0 4mm;font-weight:650}h2{font-size:16.5pt;margin:0 0 3mm;color:#d8811b;font-weight:650;break-after:avoid}
h3{font-size:11.8pt;margin:5.5mm 0 1.5mm;break-after:avoid}p{margin:0 0 2.6mm}ul,ol{margin:0 0 3mm;padding-left:6mm}li{margin:0 0 1.3mm}
section{break-before:page}section.flow{break-before:auto;margin-top:9mm}section.keep{break-before:auto;break-inside:avoid;margin-top:11mm}#c1{break-before:page;margin-top:0}.blk{break-inside:avoid}
table{border-collapse:collapse;width:100%;margin:0 0 4mm;font-size:9.1pt}th{text-align:left;background:#eef0f2;font-weight:600}
th,td{padding:1.5mm 2.2mm;border-bottom:.3mm solid #d8dce0;vertical-align:top}tr{break-inside:avoid}thead{display:table-header-group}
td:first-child{font-weight:600}td.r{white-space:nowrap;font-variant-numeric:tabular-nums}
code{font:9.2pt Consolas,monospace;background:#f1f2f4;padding:0 .8mm;border-radius:.6mm;overflow-wrap:anywhere}
.note{border:.3mm solid #cfd5da;background:#f7f8f9;border-radius:1.2mm;padding:2.6mm 3.4mm;margin:0 0 4mm;break-inside:avoid}.note b:first-child{color:#d8811b}
ol.steps{list-style:none;padding:0;counter-reset:s}ol.steps>li{counter-increment:s;position:relative;padding:0 0 0 9mm;margin:0 0 2.1mm;break-inside:avoid}
ol.steps>li:before{content:counter(s);position:absolute;left:0;top:.2mm;width:6mm;font-weight:650;color:#d8811b}
.done{border-top:.3mm solid #cfd5da;padding-top:2mm;margin-top:3mm;break-inside:avoid}.meta{color:#5b656e}
.toc{columns:2;column-gap:10mm;list-style:none;padding:0}.toc li{break-inside:avoid;margin:0 0 1.1mm}.toc a{color:inherit;text-decoration:none}
a{color:inherit}svg{display:block;margin:2mm auto 4mm;max-width:100%}svg text{font:11px 'Segoe UI',Arial}
"""
def page(title, body):
    body = body.replace("¦", chr(92))   # Python 3.10 allows no backslash inside f-string braces
    return f"<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'><title>{E(title)}</title><style>{CSS}</style></head><body>{body}</body></html>"
def steps(*x): return "<ol class='steps'>" + "".join(f"<li>{i}</li>" for i in x) + "</ol>"
def done(t): return f"<p class='done'><b>Check &amp; Validate:</b> Make sure {t}</p>"
def note(h, t): return f"<div class='note'><b>{h}</b> {t}</div>"
def table(head, rows, rcol=()):
    return "<table><thead><tr>" + "".join(f"<th>{h}</th>" for h in head) + "</tr></thead><tbody>" + "".join("<tr>" + "".join(f"<td{' class=r' if i in rcol else ''}>{c}</td>" for i, c in enumerate(r)) + "</tr>" for r in rows) + "</tbody></table>"
def params(ps): return table(["Setting", "Range", "Starts at", "What it does"], [[E(p["n"]), f"{num(p['lo'])} to {num(p['hi'])}", num(p["d"]), E(p["t"])] for p in ps], (1, 2))
def about(xs): return table(["Name", "What it does"], [[E(x["n"]), E(x["a"])] for x in xs])
MT = "https://github.com/Aidan601/MTPlugins/releases"; BL = "https://github.com/Blakintosh/bo3-shaders/releases"
CREDITS = f"""<p>Super Terrain by JustinFilly. It runs on <a href="{MT[:-9]}">MTPlugins</a> by Figglebottom and is built with its plugin SDK. The optional tessellation uses
<a href="{BL[:-9]}">Blakintosh Shaders</a> by Blakintosh. Call of Duty and the Black Ops III Mod Tools belong to Activision and Treyarch, who did not make or endorse this toolset.</p>"""

# ------------------------------------------------------------------ Quick Guide
L = {x["n"]: x for x in ref["layers"]}
groups = {}
for n in ref["nodes"]: groups.setdefault(n["g"], []).append(n["n"])
quick = f"""
<h1>Super Terrain Quick Guide</h1>
<p class="meta">Black Ops III Super Terrain Toolset, version 1.0.16, by JustinFilly</p>
<p>Super Terrain is a plugin for Radiant, the Black Ops III level editor. You sculpt and paint a landscape in the 3D view, and it writes the result into your map as ordinary terrain patches, models, FX and probes.
This guide lists every tool and what it is for. To learn how to build a level with them, open <b>Super Terrain Workflow</b>.</p>
<h2>Install</h2>
{steps("Install the Black Ops III Mod Tools from Steam (Library, Tools) and start the Mod Tools Launcher once.",
 f'Close Radiant if it is open. Install <a href="{MT}">MTPlugins</a> 1.1.3 or newer with its setup program. It adds plugin support to Radiant.',
 f'Optional, for tessellated ground: run the <a href="{BL}">Blakintosh Shaders setup</a> and tick <b>Tessellation</b>. Do this after MTPlugins, because the preview in Radiant needs it. Everything else works without it.',
 "Open the folder <b>Drag into Black Ops III folder</b> and drag the <b>bin</b> folder inside it onto your <code>Call of Duty Black Ops III</code> folder. Choose to merge or replace if Windows asks.",
 "Start Radiant and press <b>Ctrl+Shift+P</b>. Tick <b>Super Terrain</b>. The panel and the Super Terrain menu appear.")}
{note("What tessellation adds.", "The height map really bends the surface up close, so stones and ruts stand out.")}
<h2>The two windows</h2>
{table(["Window", "What it is for"], [["Super Terrain", "The main panel: layers, biomes, brush, lighting, size and place, patches. <b>Build in map</b> at the top writes the terrain into your map."],
 ["Super Terrain Workspace", "Four tabs: Material editor, Rules graph, Base materials and FX. Open it from the Super Terrain menu."]])}
<p>Hold the cursor on any control for a second to see what it does.</p>
<section><h2>Layer types</h2>
<p>The terrain is a stack of layers. Each one changes the ground below it in the list. Choose a type and press <b>Add layer</b>.</p>
{about(ref["layers"])}</section>
<section class="keep"><h2>Brushes</h2>
<p>Tick <b>Sculpt in 3D view</b> or press <b>Ctrl+Shift+T</b>, then drag on the ground. Shift lowers or erases. Alt+click picks a height, or the place to copy from with Clone.</p>
{about(ref["brushes"])}
{table(["Brush setting", "What it does"], [["Edit height / Edit alpha", "Height sculpts a Paint Height layer. Alpha hides or shows parts of the selected layer."], ["Size, Softness, Strength", "How wide the brush is, how gently its edge fades, and how fast it works."], ["Set / stamp height", "The height for the Set height brush, and how tall a stamp is."], ["Stamp gap, Turn stamps at random", "Spacing and direction of stamps when you drag a row of them."]])}
</section><section><h2>Tools in the Super Terrain panel</h2>
{table(["Tool", "What it does"], [
 ["Build in map", "Writes the terrain into the map. Pressing it again replaces the old patches."],
 ["Undo / Redo", "Steps back and forward through terrain edits. Use these instead of Ctrl+Z for brush strokes and sliders."],
 ["Update map live", "Shows changes in the map as you make them. Turn it off if Radiant feels slow."],
 ["Road, River, Path", "Ready settings for a Spline layer. Click the ground to add points. Even slope and Drop to ground tidy the points."],
 ["Auto cover and Rules", "Place a material, clutter or FX by slope, height and 14 kinds of rule instead of painting it all by hand."],
 ["Fit clip to selected brush", "Gives every copy of a clutter model a simple clip box, sized from one brush you draw."],
 ["Turn into normal models", "Lets go of a clutter layer's models so you can move them by hand."],
 ["Update objects / Show objects", "Finds buildings and props in the map so clutter stays out of them, and outlines what was found."],
 ["Biomes", "Save a set of materials, clutter, FX and rules under one name, then paint it as one. Works in any map."],
 ["Place reflection probes", "Tiles the terrain with reflection probe boxes at the spacing and quality you choose. Remove probes takes them out."],
 ["New terrain", "Starts from Flat, Rolling hills, Mountains or Terraces."],
 ["Centre on map / on selection", "Moves the terrain to the middle of the map or to what you selected."],
 ["Learn from selected patch", "Copies the patch format your Radiant uses. Needed once, before the first build."],
 ["One tessellated surface", "Builds the ground and the first 3 Blend Material layers as one Blakintosh Shaders tessellation material."],
 ["Fit tess spacing to the collision limit", "Raises the tessellation spacing on big terrains so bullet collision stays inside the game's limit."],
 ["Flip facing", "Turns the ground over if you can only see it from below."],
 ["Remove patches from map", "Takes the terrain and its clutter out of the map. The layers stay, so Build in map brings it back."]])}
</section><section><h2>Tools in the Workspace</h2>
{table(["Tab", "What it does"], [
 ["Material editor", "Finds your materials, makes a <code>_tess</code> copy of each without touching the original, and edits depth, contrast and smoothing. It also makes height maps from the occlusion, gloss, colour or normal map."],
 ["Rules graph", "Rules as a node graph, for where a layer shows (alpha) or how it is tinted (colour). " + str(len(ref["nodes"])) + " nodes, each with a small preview."],
 ["Base materials", "A library of your saved tessellation looks, in groups such as Snow or Rain, to use in any map."],
 ["FX", "Lists the effects in <code>share¦raw¦fx</code>, adds them to FX layers, saves FX presets and shows how many the terrain places."]])}
<h3>Rules</h3>{about(ref["rules"])}
<h3>Rules graph nodes</h3>{table(["Group", "Nodes"], [[E(g), E(", ".join(v))] for g, v in groups.items()])}
</section><section class="flow"><h2>Good to know</h2>
<ul><li>The terrain is saved beside the map as <code>&lt;map&gt;.map.superterrain</code>. Keep the two files together and back up both.</li>
<li>Work on a copy of a map, or a new one, until you know the tools.</li>
<li>At most {5} blend materials can show at once.</li>
<li>Two plugins use Ctrl+Shift+T: Super Terrain and MTPlugins' Team Create. If the shortcut opens the wrong one, use the tick box or the Super Terrain menu.</li>
<li>The colour side of the Rules graph has not been checked in game. Whether a tint shows depends on the material.</li>
<li>To uninstall, delete <code>bin¦plugins¦SuperTerrain</code>. This also deletes your saved biomes and presets, so copy those folders first. Maps you built keep their terrain.</li></ul>
<h2>Credits</h2>{CREDITS}</section>"""
open(os.path.join(here, "Super Terrain Quick Guide.html"), "w", encoding="utf-8").write(page("Super Terrain Quick Guide", quick))

# ------------------------------------------------------------------ Workflow
volumes = """<svg width="600" height="262" viewBox="0 0 600 262" role="img" aria-label="Side view: the skybox brushes surround the sun volume, which surrounds the umbra volume, which surrounds the terrain">
<rect x="17" y="9" width="566" height="244" fill="#fff" stroke="#5b656e" stroke-width="10"/><text x="32" y="31" fill="#3a434b">Skybox: six sky brushes, always outside the sun volume</text>
<rect x="50" y="42" width="500" height="186" fill="#fdf3e3" stroke="#c98a1b" stroke-width="1.5"/><text x="60" y="59" fill="#8a5a06">volume_sun: always inside the skybox</text>
<rect x="82" y="70" width="436" height="140" fill="#eaf1f8" stroke="#4678a8" stroke-width="1.5"/><text x="92" y="87" fill="#2d5880">umbra_volume: a little smaller</text>
<path d="M115 178 C160 158 190 146 235 162 S320 186 365 166 S450 136 485 166 L485 192 L115 192 Z" fill="#a9b98b" stroke="#5f7040"/><text x="252" y="188" fill="#2f3a1c">Super Terrain</text>
<rect x="320" y="132" width="34" height="38" fill="#cfd3d7" stroke="#6b747c"/><text x="308" y="125" fill="#444c54">buildings</text></svg>"""
stack = """<svg width="560" height="196" viewBox="0 0 560 196" role="img" aria-label="A sensible layer order, from shape at the bottom to finishing touches at the top">
<g fill="#eef0f2" stroke="#8b949c"><rect x="20" y="8" width="250" height="26"/><rect x="20" y="38" width="250" height="26"/><rect x="20" y="68" width="250" height="26"/><rect x="20" y="98" width="250" height="26"/><rect x="20" y="128" width="250" height="26"/><rect x="20" y="158" width="250" height="26"/></g>
<g fill="#1d2329"><text x="30" y="25">Clutter and FX</text><text x="30" y="55">Blend Material</text><text x="30" y="85">Paint Height (finishing touches)</text><text x="30" y="115">Spline (roads, rivers, paths)</text><text x="30" y="145">Distort, Erosion, Smooth</text><text x="30" y="175">Noise, Peaks or Heightmap</text></g>
<g fill="#5b656e"><text x="288" y="25">what stands on the ground</text><text x="288" y="55">what covers the ground</text><text x="288" y="85">your hand edits, on top of everything below</text><text x="288" y="115">flattens the ground along a line</text><text x="288" y="145">makes the shape look natural</text><text x="288" y="175">the big shape, at the bottom of the list</text></g></svg>"""
CH = []
def ch(t, b): CH.append((t, b))
ch("Install and check", f"""<p>Do this once per PC, in this order, before you open the editor.</p>
{steps("In Steam, open Library, show <b>Tools</b>, and install <b>Call of Duty: Black Ops III - Mod Tools</b>.", f'Close Radiant if it is open, then run the <a href="{MT}">MTPlugins setup</a> (1.1.3 or newer).',
f'Optional, for tessellated ground: run the <a href="{BL}">Blakintosh Shaders setup</a> and tick <b>Tessellation</b>. Do this after MTPlugins, because the preview in Radiant needs it. Everything else works without it.',
"Drag the <b>bin</b> folder from <b>Drag into Black Ops III folder</b> onto your <code>Call of Duty Black Ops III</code> folder.",
"Start the Mod Tools Launcher from Steam and press the Level Editor button to open Radiant.", "Press <b>Ctrl+Shift+P</b> and tick <b>Super Terrain</b>.")}
{done("the Plugins window lists Super Terrain 1.0.16 by JustinFilly, and Radiant has a Super Terrain menu.")}
<h3>Moving around in Radiant</h3>
{table(["Where", "Control", "What it does"], [["3D view", "Right-drag", "Move forward, back and sideways"], ["3D view", "Ctrl+right-drag", "Move up, down and sideways"], ["3D view", "Shift+Ctrl+right-drag", "Look around"], ["Both", "Shift+left-click", "Select"], ["2D view", "Left-drag", "Draw a brush"], ["2D view", "Right-drag, wheel", "Move the grid, zoom"], ["2D view", "Ctrl+Tab", "Switch between top, front and side"], ["Any", "Esc / Space", "Deselect / clone the selection"], ["Any", "F4", "Move the camera to the selection"], ["Any", "F6 / F8", "Fullbright / real lighting"]])}
<p class="meta">These are the default keys. Yours may differ if you changed the camera mode or key bindings.</p>""")
ch("Create the map", f"""<p>The launcher makes a small working level from a template. It already holds a floor, a closed box of sky brushes, a sun volume, an umbra volume, spawns and one reflection probe, so you adjust these instead of making them.</p>
{steps("In the Mod Tools Launcher, press <b>Add Map</b>.", "Type a name that starts with <code>mp_</code> for multiplayer or <code>zm_</code> for zombies, such as <code>mp_valley</code>. The launcher refuses other names. Use lower case letters, numbers and underscores.",
"Pick the matching template: MP Mod Level or ZM Mod Level.", "Click the new map's name in the list, then press the Level Editor button.", "In Radiant, look at the map in the 3D view and in the 2D top view.", "Save with <b>Ctrl+S</b>.")}
{done("the template level is open in Radiant and saved.")}""")
ch("Ensure the map compiles and runs", f"""<p>Build and play the untouched template now. If it works, any later problem comes from something you added.</p>
{steps("In the launcher, tick the box beside your map.", "Under Build Options tick <b>Compile</b>, <b>Light</b>, <b>Link</b> and <b>Run</b>.", "Press <b>Build</b> and watch the output window. The first build is the slowest.", "Walk around the template level, then close the game.")}
{table(["Option", "What it does"], [["Compile", "Turns the map file into game geometry and collision."], ["Light", "Bakes and exports the lighting."], ["Link", "Packs the map and everything it uses into a file the game can load."], ["Run", "Starts the game on your map."]])}
{done("you can walk around the template level in the game.")}""")
ch("Plan the size", f"""<p>Pick the size first, because the sky, the volumes and the probes all depend on it. Terrain width is <b>patches a side x 8 x point spacing</b>. One unit is one inch.</p>
{table(["Patches a side", "Point spacing", "Width", "Use it for"], [["4", "64", "2048", "A test, or a very small arena"], ["8", "64", "4096", "The example in this workbook"], ["12", "64", "6144", "A large map"], ["16", "64", "8192", "The tool's starting size. Slower to build."], ["16", "128", "16384", "Distant scenery, with coarser ground"]])}
{steps("Sketch the level from above on paper: two or three routes, the main landmark, and where players start.", "Mark which parts are playable and which are only seen from a distance.", "Write down the size. This workbook uses 8 patches a side at spacing 64: 4096 units wide, from -2048 to 2048.")}
{note("Start small.", "You can raise <b>Patches a side</b> later. A small level gets played and improved sooner.")}
{done("you have a sketch and a terrain width.")}""")
ch("Set the sky and sun", f"""<p>The sky and sun come from one asset, called an <b>ssi</b>. The template uses <code>default_day</code>, which is fine for a blockout. Change it now only if your level needs another time of day.</p>
<h3>Use an ssi that already exists</h3>
{steps("Open APE, the Asset Property Editor, from the launcher. Set the Types filter to <b>ssi</b> to see the ones you have.", "In Radiant, select the <code>volume_sun</code> entity: the big box around the level.", "In Entity Info, set <code>ssi</code> and <code>ssi1</code> to the name of the ssi. <code>ssi1</code> is lighting state 1, the one your map uses.", "Select any plain brush, such as the floor, so Entity Info shows the map itself (<code>worldspawn</code>). Set its <code>ssi</code> to the same name.", "Press <b>F8</b> for real lighting.")}
<h3>Make your own</h3>
{steps("In APE make a new GDT for your map's lighting, so it stays apart from everything else.", "Add an asset of type <b>ssi</b> and set the sun's colour, strength and direction.", "To use your own sky picture, make three more assets: an image from a sky <code>.exr</code>, a material that uses the image, and a model that uses the material. Copy the settings from an existing sky.", "Put the sky model in the ssi's <b>SkyBox Model</b> field, save, and use the ssi as above.")}
{note("Sky missing in game?", r"The template's zone file, <code>usermaps¦&lt;map&gt;¦zone_source¦&lt;map&gt;.zone</code>, has the line <code>xmodel,skybox_default_day</code>. Add a line like it with your sky model's name.")}
<p>The mod tools' own guide has pictures of each asset: <code>docs_modtools¦SunSky_Light_SetUp.pdf</code> in your Black Ops III folder.</p>
{done("the sky and the direction of the sun look right in the 3D view.")}""")
ch("Resize the skybox and the sun volume", f"""<p>Three boxes surround the level, one inside the other. The outermost is the <b>skybox</b>: six brushes with the <code>sky</code> material that close the level in on every side. Inside it is <code>volume_sun</code>, the only space where sun and sky light exist. It also acts as the probe of last resort for everything a local probe does not cover. The umbra volume sits inside both, and is the next chapter.</p>{volumes}
{note("Important: keep the skybox outside the sun volume.", "Always move the skybox brushes out before you enlarge the sun volume, and keep all six fully outside it. A sun volume that crosses the skybox walls causes <b>BSP leaks</b>. So does any gap between the skybox brushes.")}
<h3>First, move the skybox brushes out</h3>
{steps("In the top view, select one skybox wall and move it outwards. The template's walls start at 2048 from the middle. For this 4096 example, put the inner faces at -2560 and 2560. Do all four walls.", "Stretch each wall sideways until it meets its neighbours again. The corners must overlap or touch, with no gap.", "In a side view, move the skybox floor below your lowest ground. For this example put its top face at -576, because hills also dip below the base height.", "Move the skybox ceiling above your tallest hill or building. For this example put its underside at 1152.", "Stretch the floor and ceiling out to cover the walls, and stretch the walls up and down to meet them.")}
<h3>Then, resize the sun volume inside it</h3>
{steps("Select <code>volume_sun</code>. The Entity Browser lists it under Volumes if you ever need a new one.", "In the top view, drag its sides out past the terrain, but not as far as the skybox. For this example go to -2432 and 2432, which leaves 128 units to the skybox as the template does.", "In a side view, set its bottom to -512 and its top to 1024, again inside the skybox.", "If shadows look rough, lower <code>shadowSplitDistance</code> a little. Lower is sharper but uses more memory.")}
{note("Rules for the sun volume.", "It must stay a box with six sides. Do not rotate, cut or clip it, and do not let two sun volumes overlap.")}
<p>If you make the level bigger or taller later, repeat this chapter in the same order: skybox first, then the sun volume.</p>
{done("the terrain area is inside the sun volume, all six skybox brushes are fully outside the sun volume, and the skybox has no gaps. Look in the top view and in both side views.")}""")
ch("Resize the umbra volume", f"""<p>Umbra works out what the player cannot see, so the game does not draw it. <code>umbra_volume</code> tells it which space to look at. Ground outside the volume can show or hide wrongly.</p>
{steps("Select <code>umbra_volume</code>, the box just inside the sun volume.", "Drag its sides past the terrain, but keep it inside the sun volume. The template leaves 256 units around its floor, so for this example go to about -2304 and 2304.", "Set its bottom below your lowest ground and its top over your tallest building, still inside the sun volume. For this example use -448 and 960.", "Do the same with <code>volume_fpstool</code>, which the template places for performance measuring.", "Save.")}
{note("Later.", "Once hills and buildings are in, solid walls and ground are what hide things from the player. Long open views cost the most, so break them up with a ridge or a building.")}
{done("the skybox, sun volume, umbra volume and terrain sit inside each other as in the picture in chapter 6.")}""")
ch("Teach the tool your patch format", f"""<p>Super Terrain copies the exact format of a terrain patch made on your PC. You do this once, not once per map.</p>
{steps("In the 2D top view, make one small flat terrain patch: draw a flat brush and choose <b>Simple Terrain Patch</b> from Radiant's Patch menu or toolbar.", "Give it a normal ground material from the Texture Browser. Do not use one made for blending.", "Keep it selected. In the Super Terrain panel, under <b>Patches</b>, press <b>Learn from selected patch</b>.", "Delete the sample patch.")}
{done("the Patches section says &ldquo;Patch format: learned&rdquo;.")}""")
ch("Build the first terrain", f"""<p>Get a rough shape into the map quickly. You refine it afterwards.</p>
{steps("Under <b>Size and place</b> set Patches a side to 8, Point spacing to 64 and Base height to 0.", "Press <b>Centre on map</b>.", "Choose <b>Rolling hills</b> and press <b>New terrain</b>. A wireframe shows it in the 3D view.", "Under <b>Patches</b>, check the ground material. Type another name if you like.", "Press <b>Build in map</b>.", "If you only see the ground from below, tick <b>Flip facing</b> and build again.", "Delete the template's grey floor and its small test wall.", "Save. The terrain is saved beside the map as <code>&lt;map&gt;.map.superterrain</code>.")}
{done("hills fill the space inside the volumes, and the old floor is gone.")}""")
ch("Shape the ground", f"""<p>Work from big to small: the overall shape first, then natural wear, then hand sculpting where players walk.</p>{stack}
{steps("Click the <b>Noise</b> layer. Height sets how tall the hills are, Scale how wide. For a playable area try a Height around 150 to 250.", "Add an <b>Erosion</b> layer above it for gullies and natural slopes. Use Undo if you preferred it before.", "Select the top <b>Paint Height</b> layer. New terrain puts one there for you.", "Tick <b>Sculpt in 3D view</b> and drag on the ground. Shift lowers.", "Use <b>Flatten</b> to make level pads for buildings, spawns and the main fighting areas.", "Use <b>Smooth</b> on anything too bumpy to run over.", "Raise the edges of the map with a big, soft brush, so players see hills there and not the end of the world. Keep every hill inside the sun volume, or repeat chapter 6.", "Untick Sculpt in 3D view when you want to select things again.")}
{table(["Brush", "Reach for it when"], [["Raise / lower", "You want hills, dips and ridges"], ["Clay", "You want to build up a shape in soft strokes"], ["Flatten", "You need a pad at the height where you first click"], ["Set height", "You need an exact height, typed or picked with Alt+click"], ["Noise", "A flat area looks too clean"], ["Clone", "You want the same shape in a second place"], ["Stamp", "You have a picture of a crater or rock shape to press in"]])}
{done("you can fly over the level and recognise the routes from your sketch.")}""")
ch("Lay roads, rivers and paths", f"""<p>A Spline layer shapes the ground along a line, so routes stay smooth to run and drive on.</p>
{steps("Add a <b>Spline</b> layer above the hills and erosion.", "Press <b>Road</b>, <b>River</b> or <b>Path</b> for sensible settings.", "Tick <b>Sculpt in 3D view</b> and click the ground to place points along the route.", "Drag a point to move it, click the line to add one in between, Shift+click to delete one.", "Press <b>Even slope</b> so it climbs steadily.", "Set <b>Width</b> to suit the fight: at least 160 for a lane with cover on both sides.", "Raise <b>Edge blend</b> if the banks are too steep.", "Changed the hills afterwards? Press <b>Drop to ground</b>.")}
{note("Rivers are dry.", "The River button digs the bed. Add the water yourself.")}
{done("the main routes are smooth from one end to the other.")}""")
ch("Block out the buildings", f"""<p>Use plain brushes. A blockout answers one question: is the layout fun? Leave detail for later. These sizes come from the mod tools' scale document, <code>docs_modtools¦Scale_Standards.pdf</code>.</p>
{table(["Thing", "Size in units"], [["Player", "32 wide; 72 tall standing, 52 crouched, 32 prone"], ["Full cover", "72 tall or more"], ["Standing cover", "48 tall: stand to shoot over it, crouch to hide"], ["Crouch cover", "36 tall"], ["Any cover", "32 wide or more"], ["Single door hole", "56 wide, 96 tall"], ["Double door hole", "110 wide, 96 tall"], ["Window hole", "56 wide, 64 tall, sill at 32"], ["One storey", "112 floor to ceiling, 128 floor to floor"], ["Wall / floor thickness", "8 / 16"], ["Hallway", "128 wide, or 160 with fighting in it"], ["Stairs", "8 rise, 12 run, at least 80 wide"], ["Standing jump", "about 100 far, 39 high"], ["Sprinting jump", "about 220 far, 50 high"]])}
{steps("Set the grid to 8 or 16.", "Draw floors, walls and cover with one plain material each, so they are easy to tell apart.", "Sink building floors slightly into the pads you flattened, so no gap shows.", "Add cover in the open ground between buildings.", "Close off the edges with brushes that use the <b>clip</b> material, tall enough that nobody can jump over. Clip is invisible and stops players.", "Press <b>Update objects</b> in Super Terrain, so clutter will keep out of the buildings.")}
{done("you can trace every route from your sketch, and no one can leave the map.")}""")
ch("Place spawns", f"""<h3>Multiplayer</h3>
{steps("Find the template's spawns: <code>mp_tdm_spawn</code>, <code>mp_tdm_spawn_allies_start</code> and <code>mp_tdm_spawn_axis_start</code>.", "Move the two start spawns to opposite ends of the map. Clone them with Space so a whole team fits.", "Spread copies of <code>mp_tdm_spawn</code> over the map, behind cover and facing into the level.", "Put every spawn on the ground, not in it. Hills may have swallowed the originals.", "Move <code>info_player_start</code> and <code>mp_global_intermission</code> out of the ground too.")}
<h3>Zombies</h3>
{steps("Move the <code>initial_spawn_points</code> and the <code>player_respawn_point</code> group to your start area.", "Resize the <code>start_zone</code> volume to cover all the ground players can reach at the start.", "Move the zombie spawners, <code>start_zone_spawners</code>, onto ground from which a zombie can walk to the players.", "Move the template's perks, box, power switch and barricades out of the hills.")}
{done("no spawn is underground or in view of the enemy's start.")}""")
ch("Paint the ground", f"""<p>The ground material covers everything. Each <b>Blend Material</b> layer adds one more on top, up to five.</p>
{steps("Add a <b>Blend Material</b> layer.", "Type a material made for blending, often ending in <code>_blend</code> or <code>_reveal</code>. Or select a patch that has it and press <b>Use selected patch's material</b>. Each layer needs a different one.", "For rock on cliffs, set Auto cover to 1 and Slope from to 30.", "For dirt you place yourself, leave Auto cover at 0, tick Sculpt in 3D view and paint. Shift erases.", "To cover a road, add a Blend Material layer, select the Spline layer, and pick that material in its drop-down.", "Add a <b>rule</b> to make it natural: Near objects for dirt along walls, Valleys for mud, Noise to break up a flat colour.")}
{table(["You want", "Try"], [["Rock on steep slopes", "Auto cover 1, Slope from 30"], ["Snow on high ground", "Auto cover 1, Height from the snow line, plus the Dither rule"], ["Mud in low places", "Auto cover 1 with the Valleys rule"], ["Dirt beside buildings", "Auto cover 1 with Near objects, then press Update objects"], ["Gravel beside a road", "Auto cover 1 with Near splines"], ["Patchy grass", "Auto cover 1 with Noise, then Contrast"]])}
<p>Rules run from the top of the list down. If you need more control, use the Rules graph (Appendix E).</p>
{done("flat, steep and worn ground each look different.")}""")
ch("Scatter clutter", f"""<p>Clutter layers place models such as grass, rocks and trees. Keep it light in a blockout: enough to judge sight lines, no more.</p>
{steps("Place one or more models in the map, select them, add a <b>Clutter</b> layer and press <b>Add selected models</b>. Then delete the ones you placed.", "Paint where they go, or raise <b>Auto cover</b>. Low numbers are sparse.", "Click a model in the layer's list to change its spacing, size, turning and leaning.", "Use the drop-down to grow it <b>Only on</b> a grass material, or to <b>Keep off</b> a road.", "Set <b>Bake lighting</b> to 0 for grass and small debris. The light bake gets much faster.", "For trees and big rocks set a <b>Clip width</b>, such as 32 for a trunk, so nobody walks through them. Or draw a brush around one copy's trunk, select both, and press <b>Fit clip to selected brush</b>.")}
{note("Watch the count.", "Most models starts at 1500 a layer, and the whole terrain never places more than 8000. Every model costs performance.")}
{done("clutter frames the routes without blocking them, and none stands inside a building.")}""")
ch("Save and paint biomes", f"""<p>A biome bundles your materials, clutter, FX and rules, so you can paint a whole look at once and reuse it in other maps. Skip this if your map has only one look.</p>
{steps("Set up the layers for one look. Give them some <b>Auto cover</b>, because layers at 0 show only where you painted by hand.", "Under <b>Biomes</b>, type a name such as Pine forest and press <b>Save as biome</b>.", "In this or another map, choose it and press <b>Add biome</b>.", "Tick Sculpt in 3D view and paint where it goes. Shift takes it away.", "To cover everything at once, set the biome's Auto cover to 1 and erase where you do not want it.", "Changed the saved file? Press <b>Update from file</b>. What you painted stays.")}
{done("two looks meet with a natural, uneven border.")}""")
ch("Add FX", f"""<p>FX layers scatter effects such as dust, mist or falling leaves. Every effect runs all the time, so use few.</p>
{steps("Choose <b>FX painting (Workspace)</b> from the Super Terrain menu and press <b>Find FX</b>.", "Filter for a word such as dust, click an effect and press <b>New FX layer with it</b>.", "Tick Sculpt in 3D view and paint a few places.", "Leave the starting settings: about 1024 units apart and at most 48 a layer.", "For rain or snow set <b>Outdoor only</b> to 1.", "Read the Cost section. Stay under 256 for the whole terrain.")}
{note("Effect missing in game?", "Add a line <code>fx,&lt;path&gt;</code> to your zone file, with the path shown in the FX tab.")}
{done("the air has some life, and the Cost section shows no warning.")}""")
ch("Tessellate the ground (optional)", f"""<p>Tessellation bends the surface to its height map up close. It needs Blakintosh Shaders. Leave it until the layout is settled.</p>
{steps(f'Skipped Blakintosh Shaders in chapter 1? Save, close Radiant, run its <a href="{BL}">setup</a> with <b>Tessellation</b> ticked, then open Radiant again.', "Open the Workspace, <b>Material editor</b>. Type the start of your ground material's name and press <b>Find materials</b>.", "Tick your ground material and each blend material, then press <b>Make _tess versions of ticked</b>. Your originals are not changed.", "Pick a copy and set <b>Max depth</b>: 2 to 4 suits ground. Press <b>Save</b>.", "If it looks wrong, make a better height map: choose <b>Made from the normal map</b>, Preview, then Save height map.", "Press <b>Update asset database</b>.", "In the main panel, tick <b>One tessellated surface</b> and press <b>Build in map</b>.")}
{note("Keep the normal names on your layers.", "Leave your ordinary materials on the ground and the Blend Material layers. The tool finds each <code>_tess</code> copy by itself. A <code>_tess</code> copy used directly, without the box ticked, shows streaks in game or does not draw.")}
<ul><li>The first 3 Blend Material layers become part of the surface. A 4th and 5th stay on top as normal.</li><li>After painting a blend layer, press Build in map again.</li>
<li>If the compile stops with <code>ASSERTION FAILURE (tot_faces == triCount)</code>, copy <code>extras¦linker.json</code> to <code>usermaps¦&lt;map&gt;¦linker.json</code> and compile again. This turns off bullet collision on the relief only, so bullets hit the flat surface.</li></ul>
{done("the ground shows real bumps in game when you walk up to it.")}""")
ch("Place probes and light the level", f"""<p>Reflection probes hold the reflections and bounced light of a place. Nearly every surface should be inside one; the sun volume only fills the gaps.</p>
{steps("Under <b>Lighting</b> set Probe spacing to 2048 and quality to Medium.", "Press <b>Place reflection probes</b>. A 4096 terrain gets 4.", "Delete the template's own <code>reflection_probe</code> in the middle, now that the new ones cover it.", "Add a probe by hand inside each building, sized to the room.", "In the 3D view press <b>F8</b> for real lighting, then click the <b>lightning bolt</b> to bake. No bolt? Turn it on under View, View Toolbar, Exposure.", "Look around. Lock the exposure at a value that looks right in the sun, between 8 and 12.", "Export with <b>File, Lighting Export</b>, or let the launcher's Light step do it.")}
<p>For quick interior light use a <code>build_light</code> from the Entity Browser, under Unsorted. Moved or resized a terrain probe? Placing again keeps the ones you changed.</p>
{done("nothing is pitch black, and shadows fall the way the sun suggests.")}""")
ch("Build and play", f"""{steps("In Super Terrain, press <b>Build in map</b> one last time, then save in Radiant.", "In the launcher tick your map, then Compile, Light, Link and Run.", "Press <b>Build</b>. Read the output for errors, not only the last line.", "Play.")}
<p>To save time, build only what changed:</p>
{table(["You changed", "Tick"], [["Terrain, brushes, models", "Compile, Light, Link, Run"], ["Only spawns or other entities", "Compile, Link, Run"], ["Only the sun, sky or probes", "Compile, Light, Link, Run"], ["Only scripts or the zone file", "Link, Run"]])}
{done("you are standing on your own terrain in the game.")}""")
ch("The blockout playtest", f"""<p>Play alone first, then with other people. Write down what happens, not how to fix it. Then fix the biggest problem and play again.</p>
<h3>Walk through it alone</h3>
{steps("Walk every route from end to end. Nothing should catch your feet.", "Time the run from each start to the middle. The two should be close.", "Try to leave the map: climb, jump and mantle everywhere along the edge.", "Look for holes, floating models, and ground that vanishes when you turn.", "Stand at the longest view. Can one player watch too much of the map?", "Check every spawn: on the ground, behind cover, facing the level.")}
<h3>Play with others</h3>
{steps("Play one full match without explaining the map.", "Note where people fight, where nobody goes, and where they get lost.", "Zombies: note where zombies get stuck, and where players can stand without being reached.", "Ask one question afterwards: which part would you change first?")}
{table(["What you saw", "What to try"], [["Everyone fights in one place", "Open a second route, or lower the ground that overlooks it"], ["A route nobody uses", "Make it shorter, or give it better cover"], ["People get lost", "Raise one landmark so it can be seen from most of the map"], ["Snipers rule", "Break the view with a ridge, using the Raise brush, or a building"], ["Players slide or stick on slopes", "Smooth or Flatten the route, or lay a Path spline"]])}
{done("you have a list of problems, the worst one is fixed, and you have played it again.")}
<p>Repeat chapters 10 to 20 until the layout holds up. Only then spend time on detail.</p>""")

APP = []
def app(t, b): APP.append((t, b))
app("Every button in the main panel", table(["Control", "What it does"], [
 ["Build in map", "Writes the terrain into the map, replacing the last build."], ["Undo / Redo", "Step through terrain edits."], ["Sculpt in 3D view", "Turns the brush on. Ctrl+Shift+T."], ["Update map live", "Shows changes as you work."], ["Wireframe", "Draws lines over the terrain."],
 ["Add layer, Up, Down, Copy, Delete", "Manage the layer stack. Untick a layer to switch it off."], ["Additive / Override", "Add the layer to the ground below, or replace the ground with it."], ["Opacity", "How strong the layer is, 0 to 1."], ["Pick heightmap...", "A PNG, or a square 16-bit .raw or .r16 file."],
 ["Add selected models / Add by name / Remove model", "Fill a Clutter layer. The first also sets a fitting spacing from the model's size."], ["Fit clip to selected brush", "Clip size for every copy, from one brush."], ["Turn into normal models", "Hands the models over to you. This cannot be undone in the panel."],
 ["Add rule, Rule up, Rule down, Delete rule", "Manage the rules of a layer."], ["Multiply, Add, Subtract, Lighten, Darken", "How a rule joins the ones above it: only where both agree; this as well; take this away; the stronger; the weaker."], ["Invert", "Turns a rule around."],
 ["Update objects / Show objects", "Reads buildings and props again, and outlines them in orange."], ["Add biome, Save as biome, Update from file", "Use and save biomes."], ["Edit height / Edit alpha", "Sculpt, or hide and show parts of a layer."], ["Pick stamp... / Clear layer", "Choose the stamp picture. Wipe what you painted on the layer."],
 ["Probe spacing, quality", "256 to 16384 units. Low 1x, Medium 2x, High 4x resolution."], ["Place reflection probes / Remove probes", "Probes you changed by hand are kept when placing, but removed by Remove."], ["New terrain", "Flat, Rolling hills, Mountains or Terraces. Replaces your layers; Undo brings them back."],
 ["Patches a side", "1 to 32."], ["Point spacing", "Units between points. 64 is a good start."], ["Corner X, Corner Y, Base height", "Where the terrain sits."], ["Centre on map / on selection", "Move it for you."],
 ["Learn from selected patch", "Once per PC."], ["One tessellated surface, Fit tess spacing", "See chapter 18."], ["Flip facing", "For ground you only see from below."], ["Remove patches from map", "The layers stay in the panel."]]))
app("Layer settings", "".join(f"<div class='blk'><h3>{E(l['n'])}</h3><p>{E(l['a'])}</p>" + (params(l["p"]) if l["p"] else "") + "</div>" for l in ref["layers"]))
app("Settings of each clutter model or effect", "<p>Click a model or effect in its layer's list to see these. New effects start sparser than the numbers here: Spacing 1024, Amount 0.5, Paint from 0.25, Room 384 and Random delay 2000. Added models take their Spacing, Room and Clip height from their size.</p>" + params(ref["model"]))
app("Rules", "<p>Every rule also has a Strength, from 0 (off) to 1 (full). A layer holds up to 16 rules.</p>" + "".join(f"<div class='blk'><h3>{E(l['n'])}</h3><p>{E(l['a'])}</p>" + params(l["p"]) + "</div>" for l in ref["rules"]))
gn = {}
for n in ref["nodes"]: gn.setdefault(n["g"], []).append(n)
app("The Rules graph", steps("Pick a Blend Material, Clutter or FX layer in the main panel, then open the Workspace's Rules graph tab.", "Choose <b>Material Alpha Rules</b> for where the layer shows, or <b>Material Color Rules</b> to tint a Blend Material layer.", "Press <b>Start from example</b> for a small working graph.", "Pick a node and press <b>Add node</b>, or double-click the canvas.", "Drag from the dot on a node's right to a dot on another's left to join them.", "Click a node to change its settings under Properties.")
 + "<p>Middle or right drag moves the canvas and the wheel zooms. Arrange tidies the nodes, Frame all fits them in view. While <b>Use this graph</b> is ticked, the graph replaces the layer's Rules list. The colour side has not been checked in game.</p>" + "".join(f"<h3>{E(g)}</h3>" + table(["Node", "What it does", "Settings"], [[E(n["n"]), E(n["a"]), E(", ".join(p["n"] for p in n["p"])) or "None"] for n in v]) for g, v in gn.items()))
app("Material editor settings", table(["Setting", "Range", "What it does"], [
 ["Max depth", "0 to 32", "How far the height map moves the surface, in units. 2 to 4 suits ground, 1 to 3 suits bricks."], ["Height offset", "0 to 1", "1 carves the dark parts down, so the top stays level with the collision. 0 raises the bright parts."], ["World projection", "0 to 2048", "0 follows the texture, which suits terrain. Above 0 lays the height from above, this many units a repeat."], ["Fade distance", "0 to 20000", "Decals only: relief fades out beyond this."], ["Cavity", "0 to 1", "Decals only: darkens the bottom of holes."], ["Contrast", "0.25 to 4", "Makes high higher and low lower."], ["Smoothing", "0 to 0.02", "Softens spikes."], ["Fine detail", "0 to 1", "Height made from the normal map only. Low keeps big shapes, high keeps grain."], ["Occlusion mix", "0 to 1", "Height made from the normal map only. Darkens cracks."]], (1,))
 + "<p>Height sources: Ambient occlusion map (quick, fine for most ground), Gloss map, Colour map, Made from the normal map (best for stones, bricks and cobbles). Tick <b>Invert</b> if high and low are swapped, and <b>Normal map is OpenGL style</b> if stones come out as dents. Materials with cut-out holes, such as fences, cannot be tessellated and are skipped.</p><h3>Base materials</h3><p>Pick a material in the Material editor, then on the Base materials tab type a name and a group and press <b>Save as base material</b>. Later, click it and press <b>Use as ground material</b> or <b>Put on selected layer</b>. Press Update asset database before using a new one.</p>"
 + note("Decal copies.", "The <code>_tess</code> copies of blend materials use parallax decal shaders that are not part of this toolset or of Blakintosh Shaders. As a source for One tessellated surface they work without those shaders. Put directly on a patch they do not."))
app("Files the toolset writes", table(["File or folder", "What it is"], [["<code>map_source¦...¦&lt;map&gt;.map.superterrain</code>", "Your terrain's layers. Keep it with the map and back it up."], ["<code>bin¦plugins¦SuperTerrain¦biomes</code>", "Saved biomes. Copy the files to share them."], ["<code>...¦SuperTerrain¦fx_presets</code>", "Saved FX presets."], ["<code>...¦SuperTerrain¦base_materials</code>", "Base material presets. Their materials are in tess_materials.gdt, so share both."], ["<code>...¦SuperTerrain¦patch_format.txt</code>", "The patch format learned in chapter 8."], ["<code>source_data¦tess_materials.gdt</code>", "All <code>_tess</code>, base and tessellated ground materials. The last version is kept as .bak."], ["<code>texture_assets¦super_terrain¦tess_heights</code>", "Height maps you saved."]]))
app("When something goes wrong", table(["Problem", "What to do"], [
 ["Super Terrain is not in the Plugins window", "Check that <code>bin¦plugins¦SuperTerrain¦SuperTerrain.dll</code> is inside your Black Ops III folder, and that MTPlugins is 1.1.3 or newer. Restart Radiant."],
 ["Patch format: not learned yet", "Do chapter 8."], ["The ground is only visible from below", "Tick Flip facing and press Build in map."], ["Nothing happens when I drag", "Tick Sculpt in 3D view, and select a Paint Height layer with Edit height, or a layer you can paint."], ["Ctrl+Shift+T opens Team Create", "Both plugins use that shortcut. Use the tick box instead."],
 ["Clutter does not appear", "Raise Auto cover or paint it, check Slope to, and check that its material is not set to Keep off."], ["Clutter stands in a building", "Set Keep off objects to 1 and press Update objects."], ["A blend layer does not show", "Each layer needs its own material, and only five can show. Use a material made for blending."],
 ["Streaks on the ground in game", "A <code>_tess</code> material was used without One tessellated surface. Tick it and build again."], ["The new material is missing in Radiant", "Press Update asset database in the Workspace."], ["Bullets hit the air over tessellated ground", "Tick Fit tess spacing to the collision limit and build again."], ["Compile stops with tot_faces == triCount", "Copy <code>extras¦linker.json</code> to <code>usermaps¦&lt;map&gt;</code> (chapter 18)."],
 ["The compile reports a leak", "Check that all six skybox brushes are fully outside the sun volume, that they meet at every edge and corner, and that nothing you placed is outside them (chapter 6). Then compile again."], ["The level is black", "Check that everything is inside volume_sun, then bake again with the Light box ticked."], ["Parts vanish as you turn", "Check that everything is inside umbra_volume, then compile again."], ["Radiant is slow", "Untick Update map live and Wireframe, use fewer patches, or lower Most models."], ["Anything else", "In Radiant choose Plugins, Report a problem. Attach the zip to an issue on the Super Terrain GitHub page. It can hold your Windows user name and map names, so look through it first."]]))
app("Words used here", table(["Word", "Meaning"], [["APE", "Asset Property Editor, where materials, models and skies are set up."], ["Bake", "Working out lighting ahead of time and storing it."], ["Blockout", "A plain version of a level, to test the layout."], ["Brush", "A solid block in Radiant. In Super Terrain, also the round sculpting tool."], ["Clip", "An invisible material that stops players."], ["Entity", "Anything in a map that is not plain geometry: spawns, lights, models, volumes."], ["GDT", "A file that holds asset settings."], ["Leak", "An opening in the box around the level. The compiler needs that box to be closed."], ["LED", "The exported lighting file Radiant makes."], ["Patch", "A piece of terrain: a grid of points."], ["Probe", "A box that stores reflections and bounced light."], ["Skybox", "The six brushes with the sky material that close the level in. The sky picture itself is a model, set in the ssi."], ["ssi", "The asset with a map's sun and sky settings."], ["Umbra", "The system that skips drawing what the player cannot see."], ["Zone file", "The list of what gets packed into the map."]]) + "<h2 style='margin-top:8mm'>Credits</h2>" + CREDITS)
A = "ABCDEFGHIJ"
toc = "".join(f"<li><a href='#c{i}'>{i}. {E(t)}</a></li>" for i, (t, _) in enumerate(CH, 1)) + "".join(f"<li><a href='#a{A[i]}'>Appendix {A[i]}. {E(t)}</a></li>" for i, (t, _) in enumerate(APP))
flow = f"""<h1>Super Terrain Workflow</h1><p class="meta">A workbook for the Black Ops III Super Terrain Toolset, version 1.0.16, by JustinFilly</p>
<p>This workbook takes you from an empty launcher to a blockout you can play, even if you have never made a level. The first part is the work, in order. The steps are numbered, and each chapter ends with a Check &amp; Validate line to go through before you move on. The appendices list every tool and setting, to look things up while you work.</p>
<p>The order follows the documents Treyarch ships with the mod tools: ensure the map compiles and runs, set the sky and the volumes, make the ground, block out the layout, light it, and play it. Some details, such as adding your own probes inside buildings, are left to those documents, in <code>docs_modtools</code>.</p>
{note("Before you start.", "Work in a new map, save often, and keep a copy of both the <code>.map</code> and the <code>.map.superterrain</code> file.")}
<h2>Contents</h2><ul class="toc">{toc}</ul>""" + "".join(f"<section class='keep' id='c{i}'><h2>{i}. {E(t)}</h2>{b}</section>" for i, (t, b) in enumerate(CH, 1)) + "".join(f"<section id='a{A[i]}'><h2>Appendix {A[i]}. {E(t)}</h2>{b}</section>" for i, (t, b) in enumerate(APP))
open(os.path.join(here, "Super Terrain Workflow.html"), "w", encoding="utf-8").write(page("Super Terrain Workflow", flow))
print(len(CH), "chapters", [f"{i}:{t}" for i, (t, _) in enumerate(CH, 1)])
