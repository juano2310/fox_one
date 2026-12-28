# The web site

https://juano2310.github.io/fox_one/ is the project's site: one page, the firmware installer at
`install/`, and a page for addresses that are not there. `.github/workflows/pages.yml` builds it with
`site/build.py` and publishes it when a push to `main` changes the site (anything in `site/` but its `tools/`
and this file), after a release, or by hand: Actions > Pages > Run workflow.

It is written in the Risso Design system (the tokens and components of [rissodesign.com](https://rissodesign.com/)),
with one size of type above the system's own for the few loud lines (`.mega`). It opens with a film that plays as
the reader scrolls: Fox One turns, snaps to the back of a phone, and the phone turns round to show the app.

    index.html, 404.html     the pages. {{SITE_URL}} and {{BASE}} are filled in by build.py
    site.js                  the page's script (no libraries)
    install/                 the USB installer. Open it with ?simulate to walk through it with no board
                             (&fail=connect, &fail=write or &fail=chip for the error screens)
    src/rd-tokens.css        the Risso Design tokens, compiled from that project's tokens.json. Not edited here
    src/rd-bundle.css        the Risso Design components, as they stand. Not edited here
    src/site.css             what this site adds
    fonts/                   Archivo, Archivo Expanded and JetBrains Mono (SIL Open Font License)
    img/                     the pictures, the light layers and the copper drawing
    img/film/                the opening film: 72 frames at two widths, and film.json with the corners of the
                             phone's screen in each frame
    shots.json               where each light and the face lie in each picture (written by tools/post.py)
    build.py                 joins the stylesheet, fills in the address, checks every file is there, writes _site/
    tools/                   how the pictures and drawings are made (below)

The app keeps its own look, the Fox One design system in `docs/DESIGN.md`. This site does not use it: a
product's site is written in the studio's system, as the other products' sites are.

## Look at it on a PC

    python site\build.py
    python -m http.server 8000 -d _site        # then open http://localhost:8000

The installer has something to install when `build.py` gets a release: `gh release download --dir release`,
then `python site\build.py --release release`.

Python 3 only, no packages. `_site/` is build output and is not committed.

## Change something

| To change | Edit |
|---|---|
| Words, sections, links | `site/index.html` |
| How the site's own parts look, and all motion | `site/src/site.css` |
| What the film, the slider, the demo, the bands and the scrolling do | `site/site.js` |
| Colours, type, spacing, the shared components | In the Risso Design project, then copy `rd-tokens.css` and `rd-bundle.css` here |
| The colours of the two lights | `--led-status` and `--led-charge` at the top of `site/src/site.css` |
| When a line of the film shows | `data-from` and `data-to` on it in `site/index.html`, as fractions of the film |
| The pictures | `site/tools/` (below) |

Between `<!-- gen:name -->` and `<!-- /gen:name -->` the page holds what follows from the pictures (the light
layers of the demo's device, the layers of the device taken apart).
`tools/page.py` writes those parts; do not edit them by hand.

The demo is a stand-in for the device in the page. It speaks the messages of `docs/PROTOCOL.md` and mirrors
the demo device in the app (`lib/transport/demo_transport.dart`), cut down to three apps. If the protocol or
that demo device changes, change the `device` object in `site.js` to match.

## The pictures

No photograph is involved. The device is modelled from the files of this repository and rendered:

- the case is the meshes `hardware/case/src/fox_case.py` leaves in `src/build`, as they are;
- the face is the artwork that is UV printed on it (`hardware/case/uv`), ink and varnish;
- the parts on the board are boxes of their real height at the positions in `board_parts.json`, with a can
  over each radio module and a helical spring for each of the two Sub-GHz antennas;
- the top of the board (black mask, copper showing through, gold pads, silk) is drawn from the board's EAGLE
  file by `tools/textures.py`.

`tools/scene.py` renders with Cycles. Each of the two lights is a light group of its own, so one render gives
the picture with the studio light alone and one layer per light. `tools/post.py` turns each light's layer into
a white picture with its light as the alpha channel; the page uses it as a mask, colours it and lays it over
the picture. The page then blinks the status light as the firmware's notification service does: once for
200 ms when something worked, three times for 80 ms when it did not.

The film is `tools/film.py`: Fox One, a plain phone that is nobody's in particular, and one move in `pose()`. The
phone's screen is left black. For each frame the renderer writes down where its four corners fall, and the page
lays live HTML on them, so what the phone shows is text and not pixels. `tools/objects.py` renders the five
scenes, one everyday object for each band. Both are denoised by Cycles itself, and `tools/film_post.py` puts them
on the page's own ground, so no picture has an edge.

The device taken apart is six pictures, one whole and one per layer, rendered without perspective. Taking it
apart then only slides each layer along one line, which the page does with a spring for each layer.

The line drawing `img/copper.svg` is written by `tools/drawings.py`: the traces of the board, each joined into one
stroke so the page can let it plot itself.

The board's EAGLE file is not kept in this repository. `textures.py` and `drawings.py` read it from
`hardware/board/phone_flipper.brd`, or from wherever `FOX_ONE_BRD` points. Without it they leave the board's
texture and `copper.svg` as they are.

    pip install bpy trimesh mapbox_earcut numpy opencv-python pillow OpenEXR oidn fonttools brotli cairocffi

    python hardware/case/src/fox_case.py       # the case, as meshes           -> hardware/case/src/build
    python hardware/case/src/uv_art.py         # the face artwork              -> hardware/case/uv
    python site/tools/textures.py              # face and board artwork        -> site/tools/work/tex
    python site/tools/scene.py top
    python site/tools/scene.py apart --explode 0 --nofloor --film --tag _0
    python site/tools/scene.py apart --only shell --nofloor --film --tag _shell      # and board, cell, plate, ring
    python site/tools/post.py site             # the pictures and the layers   -> site/img, site/shots.json
    python site/tools/film.py --samples 52     # the film, about an hour. --resume carries on
    python site/tools/objects.py --samples 110 # the five scenes
    python site/tools/film_post.py             # the film's frames             -> site/img/film
    python site/tools/film_post.py objects     # the five scenes               -> site/img/with-*
    python site/tools/film_post.py stills      # the snapped pair, the link's picture -> site/img/pair-*, og.jpg
    python site/tools/drawings.py              # the copper drawing            -> site/img
    python site/tools/page.py                  # writes the generated parts of index.html

`scene.py <shot> --preview` renders small and fast, and `post.py preview <shot>` writes it out to look at.
A full set takes about two hours on two cores. `site/tools/work/` is not committed.

`post.py` denoises with the `oidn` package. Its library does not load beside `bpy`, which is why rendering and
the rest are two scripts. If Python cannot find `libtbb.so.12`, link the package's `libtbb.so.12.5` under that
name in a folder of its own and run `post.py` with `LD_LIBRARY_PATH` set to that folder.

After a change to the case, the face or the board, run all of it again: the pictures follow the files.

## The comparison

The figures for Flipper Zero come from https://flipper.net/pages/flipper-zero and the phone's from
https://www.apple.com/iphone-17/specs/, both read in December 2026. 2622 x 1206 is 3,162,132 pixels and 128 x 64 is
8,192: 386 times. Keep the second half of the table, what Flipper Zero does better, as honest as the first.

## Motion

All of it sits under `html.motion`, which the page sets only where motion can run and is welcome. Without
script, or with reduced motion asked for, the page is complete and still: text is in place, the drawings are
drawn, the film is its first picture and the snapped pair, and the device shows taken apart with a button to put
it together.

- Text rises 14 px and fades in as it enters; a band's rule draws from the left; the drawings plot themselves.
- A hairline along the nav follows how far the page has been read, and the nav marks the section on screen.
- Film: how far the section has been scrolled is how far it has run. Frames load coarse first (every sixteenth,
  then every eighth), so it can be scrubbed at once. Screens under 900 px get the smaller set. At the end the phone
  opens NFC and reads a card, over and over.
- Screen: the slider moves once by itself, from all coarse to nearly all sharp, and rests in the middle.
- Bands: each scene's picture comes up as its words arrive, and one line along the bottom draws the kind of signal
  the band carries. The line is an illustration, not a recording.
- Demo: every row and button on the phone is a request to the device, in the messages of the protocol. A dot
  crosses the line between them for each message, and the device's light blinks when the firmware would
  blink it.
- Wingman: the steps of the order arrive one after the other.
- Hardware: when it comes into view the device springs apart, layer after layer, and shows each layer once.
  The pointer over the stack, or a row, picks a layer; a click puts the device together. It takes no extra
  scrolling and plays again when it comes back into view.
- Going from one page of the site to another fades for 160 ms where the browser can do it.
