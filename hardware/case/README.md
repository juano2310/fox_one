# Fox One case

A two-part printed case for the Fox One board (70 x 89 mm, order T-H55W214417A). Outside it measures 74.8 x 106.8 x 17.8 mm. The printed parts are plain: flat faces and 45-degree corners, with both top corners cut away: the left one (seen from the face) clears the phone's camera bump and the right one matches it, which leaves a nose at the IR end. The graphics are UV printed on the flat face. `fox_case_preview.png` shows the result.

The first print did not sit flat on the phone: its top-left corner landed on the camera bump. This version cuts a notch there, and a matching one on the right (see "Camera notch" under Open points), and has not been printed yet. The fit was checked in CAD against the board file with every part at its datasheet height, and the artwork was checked against the model's hole positions. See "Open points" before you print.

## Files

`fox_case_shell.stl` is the face and the four walls in one piece, already turned face down for printing. `fox_case_plate.stl` is the back plate that sits against the phone, with the recess for the magnetic ring. The two `.step` files are the same parts for CAD. `uv/` holds everything for the UV printer. `src/` holds the model and the artwork generator.

## Printing the case

PETG or PLA in black, 0.4 mm nozzle, 0.2 mm layers, three walls. Neither part needs supports. Print the shell face down and the plate with the phone side down. The face is the surface that gets UV printed, so print it on a smooth sheet if you have one: small lettering breaks up on a coarse texture.

## UV printing the face

The artwork is laid out like a Fox screen and uses only the style's tokens: the IR nose at the top, the wolf mark as the hero, legends in uppercase mono, a table closed by hairline rules, and the wordmark in a footer bar. Every legend sits where the thing it names really is. The wolf is centred on the NFC antenna and the four corner marks are that antenna's outline. The IR window wraps round the nose, so the nose is labelled IR in its middle, and the top bar's rule runs between the two notches. "Status" and "Charge" stand beside the two light pipes, so the dot of each status tag is the real LED. "Boot" and "Reset" flank the two pinholes. The ticks on the side edges mark USB-C and microSD. The wordmark sits in a footer bar under the table, larger than on a screen (24 px against 15, with the screen's letter spacing), because on the case it is the brand. It moved there from the top bar when the camera notch took the top-left corner.

All files in `uv/` are at true size: the page is the case's outline, 74.8 x 106.8 mm, at 1545 dpi, the wolf's own resolution. Everything is pixels, in the same form as the wolf: the text and lines are drawn into one transparent image with the wolf, and there are no fonts or vector shapes anywhere. (The first version kept the text and lines as vector shapes, and only the wolf printed.)

`fox_case_uv_print.svg` is the file to print: one page holding that one image at true size. `fox_case_uv.pdf` is the same page as a PDF, and `fox_case_uv_color.png` is the image on its own (its dpi tag gives the true size, if your software reads it). All three hold exactly the same pixels. The face also carries a ghost of the board that lies under it, parts, antennas and screw posts at their true positions, printed in the style's `faint` grey so it stays behind the labels. `fox_case_uv_gloss.png` is an optional varnish pass over the wolf and the ghost. `fox_case_uv_white.png` is a white-ink layer for printers that cannot make their own. Both layers are white where the ink goes and transparent elsewhere.

`fox_case_uv_vector.svg` is the same face as a vector file, for editing: nothing but filled shapes in solid colours, the wolf from its own vector art (`src/wolf_mark.svg`) with its outlines expanded into shapes. Do not print it from xTool Studio: it did not lay white ink under the vector shapes (third test print), so the white parts vanished and the greys came out dark.

**On the xTool O1 Omni**, in xTool Studio: import `fox_case_uv_print.svg`, the one-image file, and check it is 74.8 x 106.8 mm. It comes in as a single image object: give it the same ink settings that print the wolf white. Set its print mode to Flat. Scan, then place it on the case so its edges meet the case's edges, with the nose at the IR end. Ink mode White + Color, with at least 2 white layers on the black plastic. Studio builds the white from the image itself, so leave out `fox_case_uv_white.png`. If the settings show Spot color mode instead, open the Spot color window, click Ink 1 (white), choose Smart, Color and Retain, untick Contiguous, and click a white letter, a grey label, a line of the board ghost and each shade of the wolf until all of them are highlighted; then set Ink 2 (CMYK) to 1 layer. Without that, the white text prints as nothing and the greys come out dark. For the gloss, add `fox_case_uv_gloss.png` as a second image at the same position and size, print it with varnish only, and turn on Print by grayscale.

`fox_case_uv_jig.stl` is a frame that holds the shell face up on the printer bed. Its outside is a plain 84.8 x 116.8 mm rectangle, and the case sits 5.0 mm inside it on every side (the pocket has 0.2 mm of play and follows the nose, so the case only goes in one way), so either centre the artwork on the jig or offset it 5.0 mm from a corner. The V notch marks the IR end, which is the top of the artwork. The face is 17.8 mm above the bed.

Print the face before fitting the light pipes. Run the colour file on paper taped over the jig first and check that the four holes land clear of the lettering. The nearest ink is 1.8 mm from a hole edge, so half a millimetre of error still looks right.

## Hardware

Four M2 x 12 countersunk machine screws (M2 x 14 is the longest that fits). They go through the plate and the board's mounting holes and cut their own thread in the shell's 1.75 mm pilot holes, so stop when they are snug. One magnetic ring, MagSafe size: the recess is 58.4 mm outside, 44.4 mm inside and 0.6 mm deep, for the 58 mm ring in use (any ring up to 58 mm across, with a hole of at least 44.4 mm, up to about 0.65 mm thick). Beside each notch the recess runs out through the edge of the case and the ring overhangs it by 0.1 mm; that is how it is meant to be. About 20 mm of clear 1.75 mm filament for the two light pipes. Foam tape for the battery.

## Assembly

Push an 8 mm stub of clear filament into each of the two 2 mm holes in the face until it is flush, with a drop of glue from inside. Stick the NFC flex antenna to the inside of the face behind the wolf and solder it to J4. Lower the board into the shell with the parts towards the face and the IR LED towards the slot in the top wall. Tape the battery to the underside of the board and bring its lead up around the bottom edge of the board, between the two bottom screw posts, to J2. Stick the ring into the recess, drop the plate in, and fit the four screws.

## Where things are

USB-C is on the left wall, in an opening large enough for a full plug moulding. The microSD slot is on the right wall inside a shallow scoop; the card should stand about 1 mm proud so it can be pulled. The IR LED and receiver look out of one window that wraps round the nose, with a rib between them inside: the LED looks out of the top of the nose, and the receiver, which sits under the nose's right shoulder, out of its side. On the face, the upper light pipe is the status LED and the lower one the charge LED, and the two pinholes reach BOOT (left) and RESET (right) with a paperclip. A small notch in the plate's bottom edge takes a fingernail to lift the plate out. Of the two notches either side of the nose, the left one (seen from the face) is where the phone's camera bump goes; the right one is there to match it.

## Changing it

Every dimension is a named constant at the top of `src/fox_case.py`, and every part of the layout is one at the top of `src/uv_art.py`. In PowerShell:

```powershell
pip install cadquery shapely opencv-python pillow numpy fonttools uharfbuzz
python src\fox_case.py     # the STL and STEP files, the jig, the fit check, and face.json for the artwork
python src\uv_art.py       # the files in uv\, checked against face.json; needs rsvg-convert (librsvg) on the path
python src\render.py       # only for the preview picture; needs gcc
```

Run them in that order: the artwork reads the hole positions and the outline the model wrote. The notches come from the `CAM_` constants in `fox_case.py`, the camera rim's position around the ring centre (the right notch mirrors the left); change them for another phone or case. Both scripts print "clear" when their checks pass; do not use the output if they print anything else. `FACE_RELIEF = True` in `fox_case.py` brings back the first version, with the wolf, wordmark and rule cut 0.4 mm into the face.

## Open points

**Plastic colour.** The artwork assumes black plastic and a printer with white ink. On another colour the greys and the unprinted gaps in the wolf will not read as they do in the preview.

**Colours.** On a screen the style's rules are 1 px of the `line` grey, the labels are `muted` and the text is `text`. Printed on black plastic, `line` cannot be seen and `faint` did not print, so the rules take the labels' grey, `muted` (#8E8D86), at 0.25 mm, the weight of the lettering. The text uses the wolf's own white, #FCFCFB, because `text` (#F2F1EC) got no white beside the wolf. `muted` only comes out too dark when no white goes under it, so the white layer must cover the labels and lines as well as the white text. The board's ghost is `faint` (#56554F), darker than the labels so it stays in the background; like the greys, it only prints with white under it. The script refuses lettering and lines darker than `muted`. These are the constants `TEXT`, `MUTED`, `HAIR`, `RULE` and `DARKEST` in `src/uv_art.py`.

**The table.** It lists what this board has fitted. Zigbee and Thread are left out because the ESP32-H2 is not fitted. 868 / 915 MHz is the second radio module's range.

**Camera notch.** Measured from one photo of the phone's back (a Galaxy S Ultra in a TORRAS MagSafe case), scaled by the case's printed ring, which is 56 mm across: the outer edge of the raised camera rim is 21.8 mm above the ring centre, 11.6 mm to its left (seen from the face), and 29.6 mm from it at its rounded corner. The notch keeps 0.8 mm from the rim along its straight edges and 0.7 mm at the corner, where it is an arc round the ring, and the 58 mm steel ring clears the rim by about 0.6 mm. The right corner is cut the same way so the case is symmetric. That puts the IR receiver under the nose's right shoulder, so the IR window wraps round the nose instead of being a slot in the top wall. To make room for the notch's wall above the board, the top of the case is 2 mm taller than before and the ring sits 2 mm higher on the board. A photo measurement is good to about 0.3 mm, so try the bare printed shell and plate on the phone before UV printing the face.

**Ring position.** The ring is centred 31.4 mm below the case's top edge, like a MagSafe wallet, so the case hangs below the phone's cameras with the IR end up. The board drawing has its reference ring lower, at board y = 30, but on this phone that would put the top of the case over the cameras. A plain steel ring only holds on a phone or phone case that has magnets; if yours has none, use a ring with magnets in it.

**Battery.** The bay under the board is 4.6 mm high and takes a cell up to about 58 x 72 x 4.2 mm. That makes the case 17.8 mm thick. A thinner cell lets you lower `BATTERY_BAY` by the same amount.

**125 kHz coil.** There is no dedicated bay for it. A flat coil up to about 55 x 24 mm and 2.5 mm thick fits taped to the inside of the face over the two radio modules, wired to J5. That is a fit in space only; how well it reads there has not been tested.

**iButton.** The J6 contact pads are not brought out through the case.

**Estimated heights.** The JST battery connector is taken as 6.0 mm tall and the microSD card as standing 3.8 mm out of its socket. The IR receiver is the tallest part and has 0.55 mm of air under the face. The IR LED tip has 2.7 mm to the top wall, which assumes its leads are bent as in the assembly photos.

**Ring size.** The recess is sized for the 58.0 mm ring in use (`STEEL_RING_OD` in `fox_case.py`).
