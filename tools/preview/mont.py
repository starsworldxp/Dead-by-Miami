import sys
from PIL import Image
out,cols,w=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]); fs=sys.argv[4:]
h=w*544//960; im=Image.new('RGB',(cols*w,-(-len(fs)//cols)*h))
for i,f in enumerate(fs): im.paste(Image.open(f).resize((w,h),Image.LANCZOS),((i%cols)*w,i//cols*h))
im.save(out)
