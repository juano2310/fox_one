# Fox One case

A two-part printed case for the Fox One board (70 x 89 mm, order T-H55W214417A). Outside it measures 74.8 x 104.8 x 17.8 mm. The printed parts are plain: flat faces and 45-degree corners. The graphics are UV printed on the flat face. `fox_case_preview.png` shows the result.

Nothing here has been printed or test-fitted yet. The fit was checked in CAD against the board file with every part at its datasheet height, and the artwork was checked against the model's hole positions. See "Open points" before you print.

## Files

`fox_case_shell.stl` is the face and the four walls in one piece, already turned face down for printing. `fox_case_plate.stl` is the back plate that sits against the phone, with the recess for the magnetic ring. The two `.step` files are the same parts for CAD. `uv/` holds everything for the UV printer. `src/` holds the model and the artwork generator.

## Printing the case

PETG or PLA in black, 0.4 mm nozzle, 0.2 mm layers, three walls. Neither part needs supports. Print the shell face down and the plate with the phone side down. The face is the surface that gets UV printed, so print it on a smooth sheet if you have one: small lettering breaks up on a coarse texture.

## UV printing the face

The artwork is laid out like a Fox screen and uses only the style's tokens: a top bar with the wordmark, the wolf mark as the hero, legends in uppercase mono, and a table closed by hairline rules. Every legend sits where the thing it names really is. The wolf is centred on the NFC antenna and the four corner marks are that antenna's outline. The two ticks on the top edge are the IR LED and receiver. "Status" and "Charge" stand beside the two light pipes, so the dot of each status tag is the real LED. "Boot" and "Reset" flank the two pinholes. The ticks on the side edges mark USB-C and microSD.

All files in `uv/` are at true size: the page is the case's outline, 74.8 x 104.8 mm, at 1200 dpi.

`fox_case_uv_color.png` is the print, on a transparent background. `fox_case_uv_white.png` is the white-ink layer (black means lay white): every colour sits on white, pulled in 0.03 mm so it does not show at the edges. If your software builds the white layer from transparency by itself, you only need the colour file. `fox_case_uv_gloss.png` is an optional clear-coat pass (black means gloss). It glosses the wolf, and it draws a ghost of the board that lies under the face, parts and antennas at their true positions, which is only visible when light rakes across the matt plastic. `fox_case_uv.svg` and `.pdf` are the colour artwork again with the lettering as outlines.

`fox_case_uv_jig.stl` is a frame that holds the shell face up on the printer bed. Its outside is a plain 84.8 x 114.8 mm rectangle, and the case sits 5.0 mm inside it on every side (the pocket has 0.2 mm of play), so either centre the artwork on the jig or offset it 5.0 mm from a corner. The V notch marks the IR end, which is the top of the artwork. The face is 17.8 mm above the bed.

Print the face before fitting the light pipes. Run the colour file on paper taped over the jig first and check that the four holes land clear of the lettering. The nearest ink is 1.8 mm from a hole edge, so half a millimetre of error still looks right.

## Hardware

Four M2 x 12 countersunk machine screws (M2 x 14 is the longest that fits). They go through the plate and the board's mounting holes and cut their own thread in the shell's 1.75 mm pilot holes, so stop when they are snug. One magnetic ring, MagSafe size: the recess is 57.6 mm outside, 44.4 mm inside and 0.6 mm deep, which takes rings of 54 to 57 mm outside diameter up to about 0.65 mm thick. About 20 mm of clear 1.75 mm filament for the two light pipes. Foam tape for the battery.

## Assembly

Push an 8 mm stub of clear filament into each of the two 2 mm holes in the face until it is flush, with a drop of glue from inside. Stick the NFC flex antenna to the inside of the face behind the wolf and solder it to J4. Lower the board into the shell with the parts towards the face and the IR LED towards the slot in the top wall. Tape the battery to the underside of the board and bring its lead up around the bottom edge of the board, between the two bottom screw posts, to J2. Stick the ring into the recess, drop the plate in, and fit the four screws.

## Where things are

USB-C is on the left wall, in an opening large enough for a full plug moulding. The microSD slot is on the right wall inside a shallow scoop; the card should stand about 1 mm proud so it can be pulled. The IR LED and receiver look out of one slot in the top wall, with a rib between them inside. On the face, the upper light pipe is the status LED and the lower one the charge LED, and the two pinholes reach BOOT (left) and RESET (right) with a paperclip. A small notch in the plate's bottom edge takes a fingernail to lift the plate out.

## Changing it

Every dimension is a named constant at the top of `src/fox_case.py`, and every part of the layout is one at the top of `src/uv_art.py`. In PowerShell:

```powershell
pip install cadquery shapely opencv-python pillow numpy fonttools uharfbuzz
python src\fox_case.py     # the STL and STEP files, the jig, the fit check, and face.json for the artwork
python src\uv_art.py       # the files in uv\, checked against face.json; needs rsvg-convert (librsvg) on the path
python src\render.py       # only for the preview picture; needs gcc
```

Run them in that order: the artwork reads the hole positions the model wrote. Both scripts print "clear" when their checks pass; do not use the output if they print anything else. `FACE_RELIEF = True` in `fox_case.py` brings back the first version, with the wolf, wordmark and rule cut 0.4 mm into the face.

## Open points

**Plastic colour.** The artwork assumes black plastic and a printer with white ink. On another colour the greys and the unprinted gaps in the wolf will not read as they do in the preview.

**Rules.** The style's hairlines are the `line` grey, which cannot be told from black plastic once printed, so the rules use `faint`, one step lighter. That is the one departure from the tokens, and it is the constant `RULE`.

**The table.** It lists what this board has fitted. Zigbee and Thread are left out because the ESP32-H2 is not fitted. 868 / 915 MHz is the second radio module's range.

**Ring position.** The ring is centred 31.4 mm below the case's top edge, like a MagSafe wallet, so the case hangs below the phone's cameras with the IR end up. The board drawing has its reference ring lower, at board y = 30. If you prefer that, set `RING_Y = 30.0`. A plain steel ring only holds on a phone or phone case that has magnets; if yours has none, use a ring with magnets in it.

**Battery.** The bay under the board is 4.6 mm high and takes a cell up to about 58 x 72 x 4.2 mm. That makes the case 17.8 mm thick. A thinner cell lets you lower `BATTERY_BAY` by the same amount.

**125 kHz coil.** There is no dedicated bay for it. A flat coil up to about 55 x 24 mm and 2.5 mm thick fits taped to the inside of the face over the two radio modules, wired to J5. That is a fit in space only; how well it reads there has not been tested.

**iButton.** The J6 contact pads are not brought out through the case.

**Estimated heights.** The JST battery connector is taken as 6.0 mm tall and the microSD card as standing 3.8 mm out of its socket. The IR receiver is the tallest part and has 0.55 mm of air under the face. The IR LED tip has 0.7 mm to the top wall, which assumes its leads are bent as in the assembly photos.

**Ring size.** The recess is sized for common MagSafe rings. The exact UGREEN ring from the listing was not measured.
