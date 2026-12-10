# Contact sheet of DL.Arena.GripShots output: one row per model (side, front, back), 4 models per sheet.
# Usage: python -I Tools/grip_sheet.py <Saved/GripShots/<Type>> ; writes sheet_NN.png next to the shots.
import csv, os, sys
from PIL import Image, ImageDraw

d = sys.argv[1]
rows = [r["row"] for r in csv.DictReader(open(os.path.join(d, "index.csv")))]
T, PER = 256, 4
for n in range(0, len(rows), PER):
    chunk = rows[n:n + PER]
    sheet = Image.new("RGB", (T * 3, T * len(chunk)), "black")
    draw = ImageDraw.Draw(sheet)
    for i, r in enumerate(chunk):
        for j, v in enumerate(("side", "front", "back")):
            p = os.path.join(d, f"{r}_{v}.png")
            if os.path.exists(p):
                sheet.paste(Image.open(p).convert("RGB").resize((T, T)), (j * T, i * T))
        draw.rectangle((0, i * T, 120, i * T + 14), fill="black")
        draw.text((3, i * T + 1), r, fill="yellow")
    sheet.save(os.path.join(d, f"sheet_{n // PER:02d}.png"))
print(len(rows), "rows")
