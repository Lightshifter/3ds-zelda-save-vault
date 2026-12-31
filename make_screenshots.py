from PIL import Image, ImageDraw
from pathlib import Path
root=Path(__file__).resolve().parent
for name in ("live","backups","confirm","delete","empty","extra"):
    a=Image.open(root/f"build/{name}-top.ppm").convert("RGB")
    b=Image.open(root/f"build/{name}-bottom.ppm").convert("RGB")
    im=Image.new("RGB",(420,500),(35,35,35))
    im.paste(a,(10,6));im.paste(b,(50,254))
    im=im.resize((840,1000),Image.Resampling.NEAREST)
    im.save(root/f"preview-{name}.png")
