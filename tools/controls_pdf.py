# docs/CONTROLS.pdf: the controls as a table. python tools/controls_pdf.py
from reportlab.lib.pagesizes import A4
from reportlab.lib import colors
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.platypus import SimpleDocTemplate, Paragraph, Table, TableStyle, Spacer
DARK = colors.Color(.12, .13, .22); LINE = colors.Color(.8, .81, .87); BAND = colors.Color(.9, .91, .96)
body = ParagraphStyle("b", fontName="Helvetica", fontSize=9.4, leading=11.8); bold = ParagraphStyle("s", parent=body, fontName="Helvetica-Bold")
head = ParagraphStyle("h", parent=bold, textColor=colors.white); part = ParagraphStyle("p", parent=bold, fontSize=10, textColor=DARK); small = ParagraphStyle("n", parent=body, fontSize=8.8, leading=11.5)
ROWS = [
 ("Play",),
 ("Walk, click, choose a line of dialogue", "Trigger (points with the laser)", "Left mouse button"),
 ("Choose an action (look, use, talk ...)", "Hold the trigger on something, move to the action, let go. Or click the actions below the room", "Click the action below the room, then the thing"),
 ("Usual action for a thing", "Grip", "Right mouse button"),
 ("Skip a line of speech", "Tap X (not in cutscenes)", ". (full stop)"),
 ("Skip a cutscene", "Tap Y (no other button skips)", "Esc"),
 ("Save, load, quit the game", "Menu button, left controller", "F5"),
 ("Move and look",),
 ("Forwards / backwards", "B / A, along the laser", "E / Q or mouse wheel, towards the pointer"),
 ("Left / right", "Left stick left / right", "A / D"),
 ("Up / down", "Left stick up / down", "W / S"),
 ("Turn left / right", "Right stick left / right, or turn your head", "Left / right arrow, or hold the middle mouse button and move"),
 ("Tilt up / down", "Right stick up / down, or your head", "Up / down arrow, or hold the middle mouse button and move"),
 ("Back to the start position", "Press the right stick", "Home"),
 ("Sam &amp; Max (the picture at the pointer says what a click does)",),
 ("Next picture", "Grip", "Right mouse button"),
 ("Choose a picture", "Click it in the row below the room, or hold the trigger on a thing", "Keys 1 walk, 2 look, 3 pick up, 4 talk, 5 use, 6 the thing you hold, 7 Max"),
 ("Open / close the box with your things", "Click the box, the last picture in the row / click beside the open box", "8, or click the box in the corner"),
 ("Full Throttle (hold on a thing for the badge with the four actions)",),
 ("Fist, boot, eyes, mouth", "Hold the trigger on a thing, move to the part you want, let go", "Hold the left button on a thing, move, let go. Or point and press 1 fist, 2 boot, 3 eyes, 4 mouth"),
 ("Open / close the skull with your things", "Grip / grip or trigger beside the skull", "Right mouse button, or 5"),
 ("Use a thing you carry", "Trigger on it in the skull, then trigger on the target", "Click it in the skull, then click the target"),
 ("Fights and rides", "Point where to steer or strike, trigger to strike", "Mouse, left button"),
 ("The Dig (a click does what makes sense)",),
 ("Open / close the box with your things", "Grip, or the picture below the room / a press beside the open box", "Right mouse button, or 8"),
 ("Carry a thing out of the box", "Trigger on it, then point away from the box; grip puts it back", "Click it, then move to the edge of the picture; right mouse button puts it back"),
 ("Talk", "Trigger on a person, then on a picture in the row; beside the row ends the talk", "Left mouse button"),
 ("The Curse of Monkey Island (hold on a thing for the coin with three actions)",),
 ("Hand, skull (look), parrot (talk)", "Hold the trigger on a thing, move to the part you want, let go", "Hold the left button on a thing, move, let go. Or point and press 1 look, 2 hand, 3 talk"),
 ("Open / close the chest with your things", "Grip / grip or trigger beside the chest", "Right mouse button, or 4"),
 ("Carry a thing out of the chest", "Trigger on it, then point away from the chest", "Click it, then move over the rim of the chest"),
 ("Loom (four notes make a draft)",),
 ("Choose a thing / use it", "Trigger / grip", "Left / right mouse button"),
 ("Play a note", "Trigger on a thread of the distaff", "Click a thread, or keys 1 to 8"),
 ("Texts on / off", "-", "F9"),
 ("The Last Crusade (fist fights and the biplane)",),
 ("Look at a thing", "Grip", "Right mouse button"),
 ("Punch high, middle, low", "Point at the head, belly or legs, trigger", "The same with the left mouse button; or keys 9, 6, 3 (7, 4, 1 if the other one stands on the left)"),
 ("Block high, middle, low", "Point at that height, grip", "The same with the right mouse button; or keys 8, 5, 2"),
 ("Step back", "Trigger behind Indy", "Left mouse button behind Indy; or the keys on his side"),
 ("Fly the biplane", "Hold the trigger: it flies to where you point", "Hold the left mouse button, or keys 1 to 9"),
 ("Maniac Mansion",),
 ("What fits the thing (open, pick up, read ...)", "Grip", "Right mouse button"),
 ("Another kid", "New kid in the wheel or on the panel, then a name", "Click New kid, then a name"),
 ("King's Quest VI, Space Quest IV, Quest for Glory 1",),
 ("Do the chosen action", "Trigger", "Left mouse button"),
 ("Choose an action", "Row of pictures, or grip for the next one; or hold the trigger on a thing", "Right mouse button for the next one, or keys 1 walk, 2 look, 4 talk, 5 use, 6 thing you hold; Space Quest IV: 3 smell, 7 taste; Quest for Glory: 3 run / rest, 7 spells"),
 ("Your things", "Last picture of the row; OK or a press beside the box closes it", "Key 8"),
 ("Gobliiins, Gobliins 2",),
 ("Send the goblin / do what he can", "Trigger", "Left mouse button"),
 ("Another goblin", "Trigger on him", "Click on him"),
 ("Gobliins 2: your things", "Grip", "Right mouse button"),
 ("Gobliins 2: save, load, hints", "Point at the upper edge of the picture", "Move to the upper edge of the picture"),
 ("The Legend of Kyrandia",),
 ("Do what can be done; pick up, use, give or drop a thing", "Trigger", "Left mouse button"),
 ("Your things, amulet, OPTIONS (save, load)", "Trigger on the panel below the room", "Click on the panel below the room"),
 ("Gabriel Knight",),
 ("Do the chosen action", "Trigger", "Left mouse button"),
 ("Choose an action", "Row of pictures, or grip for the next one; or hold the trigger on a thing", "Right mouse button for the next one, or the bar at the top"),
 ("Your things, tape recorder, settings", "Last pictures of the row", "The bar at the top"),
 ("Beneath a Steel Sky",),
 ("Look, walk", "Trigger", "Left mouse button"),
 ("Use, take, open, talk", "Grip", "Right mouse button"),
 ("Your things", "Bag below the room; grip takes one, a press beside it closes the bag", "Key 8, or the upper edge of the picture; right button takes one"),
 ("Blade Runner",),
 ("Walk, talk, take, look; shoot when the gun is drawn", "Trigger", "Left mouse button"),
 ("Draw the gun / put it away", "Grip", "Right mouse button"),
 ("KIA: clues, settings, save, load", "Small device below the room; Y closes it", "Key 8 or Esc; Esc closes it"),
 ("Grim Fandango",),
 ("Walk (far away: run), do what fits, talk, take", "Trigger", "Left mouse button"),
 ("Look at it", "Grip", "Right mouse button"),
 ("Only look / take / use", "Pictures below the room", "Keys 2, 3, 5"),
 ("The thing in Manny's hand", "Point at Manny himself", "Click on Manny"),
 ("What is in his coat", "Bag below the room; then left, right, and trigger in the middle to take it", "Key 8; then click left, right or in the middle"),
 ("Driving and other steering", "Trigger at the left, right, upper or lower edge; in the middle: use", "Click at an edge or in the middle"),
 ("View",),
 ("World bigger / smaller", "Hold Y / hold X. Stops at life-size (green mark) and at the normal size (blue mark); press again to go on", "-"),
 ("Room around you / flat in front", "Click the left stick", "-"),
 ("Blurred edges around the picture: darker, down to black", "Slider at the bottom of the quick menu: hold the trigger and drag", "-"),
 ("Smooth pictures / original pixels", "Hold the left stick pressed", "F2"),
 ("Things solid / flat cut-outs without sides", "Things in the quick menu", "F6"),
 ("Blade Runner, Grim Fandango: edges open / framed", "Edges in the quick menu", "F6"),
 ("Adjusting depth and drawing cut-outs",),
 ("Start / finish", "Adjust depth in the quick menu", "F3"),
 ("Move a thing nearer or further", "Hold the trigger on it and move your hand, or press B / A meanwhile", "Mouse wheel, or + / -"),
 ("Undo a step / as it was", "Grip / -", "Backspace / Del"),
 ("Draw a new cut-out", "Draw cut-outs in the quick menu, then hold the trigger and draw around it", "Hold the left button and draw around it"),
 ("Add a piece to a thing / rub a piece out", "Press Draw cut-outs again: add, rub out", "Shift + drag / Ctrl + drag"),
 ("Write your changes into a file to share", "Share my changes in the quick menu", "F4"),
 ("Touching and bare hands (VR)",),
 ("Quick menu: tabletop, sizes, your own room, skip, save", "Hold the right stick pressed. Bare hands: left palm to your face, then pinch", "-"),
 ("Touch a thing", "Come close with the controller or the index finger, then trigger or pinch", "-"),
 ("Bare hands: trigger / grip", "Pinch with the index finger / with the middle finger", "-"),
 ("Push a flat button", "With the finger; in tabletop also with the controller's tip", "-"),
 ("Move, turn, resize the room", "Other hand's grip / both grips. Bare hands: pinch beside the room / pinch with both hands", "-"),
]
data = [[Paragraph(t, head) for t in ("Action", "VR controllers", "Keyboard and mouse")]]; style = [("BACKGROUND", (0, 0), (-1, 0), DARK), ("GRID", (0, 0), (-1, -1), .5, LINE), ("VALIGN", (0, 0), (-1, -1), "MIDDLE"), ("TOPPADDING", (0, 0), (-1, -1), 4.5), ("BOTTOMPADDING", (0, 0), (-1, -1), 5)]
for r in ROWS:
    if len(r) == 1: data.append([Paragraph(r[0], part), "", ""]); n = len(data) - 1; style += [("SPAN", (0, n), (-1, n)), ("BACKGROUND", (0, n), (-1, n), BAND), ("NOSPLIT", (0, n), (-1, n + 1))]
    else: data.append([Paragraph(r[0], bold), Paragraph(r[1], body), Paragraph(r[2], body)])
def page(c, d):
    c.setTitle("RetroDepth Adventures controls"); c.setAuthor("RetroDepth Adventures"); w, h = A4; c.setFillColor(DARK); c.rect(0, h - 34 * mm, w, 34 * mm, stroke=0, fill=1)
    x = 18 * mm; y = h - 18 * mm; c.setFont("Helvetica-Bold", 30)
    for t, k in (("R", (225, 45, 45)), ("ETRO", (240, 240, 248)), ("D", (60, 205, 80)), ("EPTH ADVENTURES", (240, 240, 248))): c.setFillColorRGB(*[v / 255 for v in k]); c.drawString(x, y, t); x += c.stringWidth(t, "Helvetica-Bold", 30)
    c.setFillColorRGB(.75, .77, .87); c.setFont("Helvetica", 11.5); c.drawString(18 * mm, h - 26 * mm, "Controls")
doc = SimpleDocTemplate("docs/CONTROLS.pdf", pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm, topMargin=41 * mm, bottomMargin=14 * mm)
t = Table(data, colWidths=[50 * mm, 64 * mm, 60 * mm], repeatRows=1); t.setStyle(TableStyle(style))
doc.build([t, Spacer(1, 5 * mm), Paragraph("Both sticks only react when pushed all the way (100 %), so a worn stick does not drift.<br/>The square at the end of the laser grows and turns green on things you can use, and they get a green border.", small),
  Paragraph("Button names are those of Quest controllers. Valve Index: left A = X, left B = Y, press the left trackpad for the menu.", small)], onFirstPage=page)
