"""Build the original folded-sheet app mark. No external artwork."""
from pathlib import Path
from PIL import Image,ImageDraw
im=Image.new("RGBA",(512,512))
d=ImageDraw.Draw(im)
d.rounded_rectangle((12,12,500,500),radius=119,fill='#007c72')
d.polygon(((133,85),(287,85),(385,183),(385,423),(133,423)),fill='#f3fffc')
d.polygon(((287,85),(287,183),(385,183)),fill='#8edcc9')
d.rounded_rectangle((184,223,332,249),radius=10,fill='#007c72')
d.rounded_rectangle((184,278,307,304),radius=10,fill='#007c72')
d.rounded_rectangle((184,333,270,359),radius=10,fill='#007c72')
im.save(Path(__file__).resolve().parents[1]/'src/studio.ico',sizes=[(i,i) for i in (16,24,32,48,64,128,256)])
