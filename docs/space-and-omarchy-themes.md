# Space and Omarchy themes

## Space collection

Five themes drawn from the website's Lightspeed scene: near-black space, console amber, and light that travels from a source to a world.

| Theme | Canvas | Font | Suggested connection | Source |
| --- | --- | --- | --- | --- |
| Lightspeed | `#05070C` | Barlow | Light beam | The scene itself: amber console, red, teal, blue and lilac |
| Red Giant | `#140A0A` | Red Hat Text | Orbit | The ember and fire worlds |
| Nebula | `#120D26` | Sora | Orbit | The plum and rosewood worlds, and the dust between stars |
| Aurora | `#04141A` | Exo 2 | Light beam | The night garden and lagoon worlds |
| Moonbase | `#EDEFF3` | Titillium Web | Flight path | The moon world by day; the light theme of the set |

Turn on **Use suggested layout** before choosing one to get its connection style too. Without it, only colors, shapes and font change. Sample maps are in [examples/space-themes](../examples/space-themes).

## Connection points

The question was whether connections could be something other than branches, to suit the space themes. They can, without changing the document's structure. Every earlier style is a line or a limb that runs into the edge of a topic. The new styles stop at a visible point beside it.

| Style | Leaves the parent from | Arrives at | What it adds |
| --- | --- | --- | --- |
| Light beam | A white flare shared by all children | A small sun | A soft glow; the line under a detail glows too |
| Orbit | An open ring | A planet with one moon per level below it, up to three | Depth is visible even on a folded topic |
| Flight path | An open dock | A marked dock | A dashed course with a small ship showing direction |

The arrival point is larger when a topic has more levels below it. All three work in Horizontal, Vertical, Compact and Manual placement, and with any theme. Below 48% zoom, glows, moons, dashes and ships are dropped. Links with no room for a point draw as plain lines.

Ideas considered and left out:

| Idea | Why not now |
| --- | --- |
| Ports that people place on a node by hand | Needs new saved data, drag handles and sync rules. Automatic placement would keep moving the lines under them. |
| Straight lines between stars, as a constellation | Straight lines cross topics in Horizontal layout, and it reads less clearly than Orbit. |
| Points on relationship lines, such as wormholes | Useful, but a separate change: these lines run between topic centers and have no style setting. The best next step. |
| Moving light or ships | Would redraw the canvas constantly, which costs battery on large maps. |

## Omarchy collection

All 24 themes share JetBrains Mono, square-ish nodes and the original Omarchy treatment. Colors come from each theme's `colors.toml` in Omarchy 4.6.1. Osaka Jade is no longer part of that release, so it comes from the `master` branch of the Omarchy repository.

Catppuccin, Catppuccin Latte, Ethereal, Everforest, Flexoki Light, Gruvbox, Hackerman, Jade Horse, Kanagawa, Last Horizon, Lumon, Lupine, Matte Black, Miasma, Nord, Osaka Jade, Retro 82, Ristretto, Rose Pine, Solitude, Starship, Tokyo Night, Vantablack and White.

- Tokyo Night is the existing `omarchy` theme. It keeps its ID and colors and is now labeled "Omarchy · Tokyo Night".
- Anduril Bluechip is left out: Omarchy offers it only on matching hardware.
- The accent fills the central topic. Six branch colors follow from the terminal palette. Some are nudged toward black or white to reach 3:1 against the canvas.
- Vantablack and White are greyscale in Omarchy, and stay that way here.

These are map themes saved in the document. The application shell still follows the active Omarchy theme by itself.

## Compatibility

Older Mindarchy versions cannot open documents that use a new theme or connection. The sharing server keeps its own list of accepted names in `backend/internal/liveops/liveops.go`, so deploy the server before releasing the app. An engine test fails if the two lists differ.

## Rendering

The canvas now premultiplies vertex colors before upload, as Qt's scene graph expects. Faint layers previously rendered far too bright on the GPU. Besides the glow, this also makes the frame of a completed task fade as designed, matching exports.
