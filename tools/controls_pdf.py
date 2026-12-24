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
 ("Skip a cutscene", "Trigger (no other button skips)", "Esc"),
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
 ("View",),
 ("World bigger / smaller", "Hold Y / hold X. Stops at life-size (green mark) and at the normal size (blue mark); press again to go on", "-"),
 ("Room around you / flat in front", "Press the left stick", "-"),
]
data = [[Paragraph(t, head) for t in ("Action", "VR controllers", "Keyboard and mouse")]]; style = [("BACKGROUND", (0, 0), (-1, 0), DARK), ("GRID", (0, 0), (-1, -1), .5, LINE), ("VALIGN", (0, 0), (-1, -1), "MIDDLE"), ("TOPPADDING", (0, 0), (-1, -1), 4.5), ("BOTTOMPADDING", (0, 0), (-1, -1), 5)]
for r in ROWS:
    if len(r) == 1: data.append([Paragraph(r[0], part), "", ""]); n = len(data) - 1; style += [("SPAN", (0, n), (-1, n)), ("BACKGROUND", (0, n), (-1, n), BAND)]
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
