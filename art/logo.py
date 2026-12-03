from PIL import Image, ImageDraw, ImageFont
S=512
img=Image.new('RGBA',(S,S),(14,16,28,255)); d=ImageDraw.Draw(img)
# vertical gradient
for y in range(S):
    t=y/S; d.line([(0,y),(S,y)],fill=(int(22+20*t),int(16+4*t),int(44+30*t),255))
heights=[110,190,150,260,210,130,170]
w,g=44,16; x=(S-(len(heights)*w+(len(heights)-1)*g))//2
for i,h in enumerate(heights):
    t=i/(len(heights)-1)
    col=(int(0+255*t),int(214-134*t),int(255-75*t),255)
    d.rounded_rectangle([x,330-h,x+w,330],radius=18,fill=col)
    x+=w+g
f=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',76)
text='ModBeats'; tw=d.textlength(text,font=f)
d.text(((S-tw)/2,372),text,font=f,fill=(255,255,255,255))
img.save('art/pack.png',optimize=True)
