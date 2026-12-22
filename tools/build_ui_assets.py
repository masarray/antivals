"""Build-time derive native atlas from canonical SVG, preserving master."""
import copy, json, pathlib, re, sys, xml.etree.ElementTree as E
master,target=map(pathlib.Path,sys.argv[1:]);target.mkdir(parents=True,exist_ok=True)
NS="http://www.w3.org/2000/svg";E.register_namespace("",NS)
def tag(n):return "{"+NS+"}"+n
def find(root,name):return next(x for x in root.iter() if x.get("id")==name)
def node(parent,name,**attrs):return E.SubElement(parent,tag(name),{k.replace("_","-"):str(v) for k,v in attrs.items()})
def remove(parent,predicate):
    for child in list(parent):
        if predicate(child):parent.remove(child)
        else:remove(child,predicate)
def text(parent,x,y,value,size=13,color="#c9c3d1",anchor="start"):
    node(parent,"text",x=x,y=y,fill=color,font_family="Inter, Segoe UI, sans-serif",font_size=size,text_anchor=anchor).text=value
root=E.parse(master).getroot();root.set("height","900");root.set("viewBox","0 0 1080 900");source=copy.deepcopy(root)
# Native Aurora light calibration. Preserve the authored geometry, material
# gradients and master SVG; change only luminous accents in the derived atlas.
def relight_gradient(ident,palette):
    stops=list(find(root,ident))
    if len(stops)!=len(palette):raise ValueError("Unexpected gradient: "+ident)
    for stop,color in zip(stops,palette):stop.set("stop-color",color)
for ident,colors in {
    "shell":("#34313e","#201e29","#14131c","#22202b"),
    "wing":("#403b49","#292632","#1b1923"),
    "wing2":("#403b49","#292632","#1b1923"),
    "wingedge":("#625a6d","#23202b"),
    "bezel":("#67616e","#3c3744","#1c1a24","#100f17"),
    "dialface":("#34303e","#201e29","#16151d"),
    "pill":("#393443","#1e1b26"),
}.items():relight_gradient(ident,colors)
relight_gradient("key-enabled-v4",("#a89fc2","#e0d0ff","#c5a5ff","#9d72fa","#8055d9"))
relight_gradient("key-detected-v4",("#7ebdbb","#e4fff6","#73f6d6","#2acbc0","#158f9c"))
relight_gradient("black-enabled-v4",("#a98bea","#7855b4","#513a82","#2b203f"))
halo=list(find(root,"halo"))
if len(halo)!=3:raise ValueError("Unexpected orb halo")
for stop,color,opacity in zip(halo,("#7652c8","#4b397e","#1b1726"),(".21",".20","0")):
    stop.set("stop-color",color);stop.set("stop-opacity",opacity)
defs=root.find(tag("defs"))
# Radial lights terminate at zero opacity at their ellipse boundaries.
# Move the ellipse itself, not the gradient center, to avoid hard rims.
lights=[("aurora-violet",540,292,249,153,"#7560b0",".19"),
        ("aurora-blue",446,325,170,114,"#426aa8",".13"),
        ("aurora-rose",636,247,159,113,"#946381",".10")]
pitchLayer=find(root,"pitch-spectrum")
for ident,cx,cy,rx,ry,color,alpha in lights:
    grad=node(defs,"radialGradient",id=ident,cx=".5",cy=".5",r=".5")
    node(grad,"stop",offset="0",stop_color=color,stop_opacity=alpha)
    node(grad,"stop",offset=".54",stop_color=color,stop_opacity=str(float(alpha)*.38))
    node(grad,"stop",offset=".82",stop_color=color,stop_opacity=str(float(alpha)*.045))
    node(grad,"stop",offset="1",stop_color=color,stop_opacity="0")
    pitchLayer.insert(0,E.Element(tag("ellipse"),{"cx":str(cx),"cy":str(cy),"rx":str(rx),"ry":str(ry),"fill":"url(#"+ident+")"}))
header=find(root,"header")
for c in list(header):
    x=float(c.get("x","-1"))
    if c.get("id","") in ("undo-icon","redo-icon","preset-chevron") or (c.tag==tag("rect") and x in (711,713)) or (c.tag==tag("text") and x in (475,731,768,897,1019.5)) or c.tag==tag("circle"):header.remove(c)
node(header,"rect",x=260,y=14,width=90,height=33,rx=8,fill="#17151e",stroke="#423b4b",stroke_width=".8")
node(header,"path",d="M332 28 L337 33 L342 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")

node(header,"path",d="M579 28 L584 33 L589 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")

setup=find(root,"musical-setup")
remove(setup,lambda c:c.tag==tag("text") and c.get("y")=="106")
remove(setup,lambda c:c.get("id") in ("setup-chevron-0","setup-chevron-3"))
text(setup,33,106,"Auto · 70–1000 Hz",13,"#aaa3b7")
# Recess read-only status fields; raised, lit faces for real actions.
control=node(defs,"linearGradient",id="aurora-control",x1="0",y1="0",x2="0",y2="1")
node(control,"stop",offset="0",stop_color="#373240")
node(control,"stop",offset=".45",stop_color="#292632")
node(control,"stop",offset="1",stop_color="#1c1924")
for g in (header,setup):
    for r in g:
        if r.tag!=tag("rect"):continue
        x=float(r.get("x","0"))
        if x in (260,363,978,243,364,726,879):
            r.set("fill","url(#aurora-control)");r.set("stroke","#5b5069")
        elif x in (22,526):r.set("fill","#191823")

# Compile the approved vector paths, preserving the actual stroke styles.
ribbon=[]
wave_group=next(c for c in find(source,"pitch-spectrum") if c.tag==tag("g"))
translation=re.fullmatch(r"translate\(([-\d.]+) ([-\d.]+)\)",wave_group.get("transform",""))
if not translation:raise ValueError("Unexpected ribbon transform")
tx,ty=map(float,translation.groups())
for p in wave_group:
    if p.tag!=tag("path"):continue
    if p.get("stroke")!="url(#wave)" or not re.fullmatch(r"[MLZ\d.\s-]+",p.get("d","")):raise ValueError("Unexpected ribbon path")
    numbers=list(map(float,re.findall(r"-?\d+(?:\.\d+)?",p.get("d",""))))
    pts=[(x+tx,y+ty) for x,y in zip(numbers[::2],numbers[1::2])]
    if len(pts)!=161 or pts[0]!=pts[-1]:raise ValueError("Ribbon closure/length")
    ribbon.append((float(p.get("stroke-width")),float(p.get("opacity")),pts))
if len(ribbon)!=25:raise ValueError("Ribbon count")
gradient=find(source,"wave")
stops=[]
for c in gradient:
    rgb=c.get("stop-color").lstrip("#")
    stops.append((float(c.get("offset","0")),int(rgb[0:2],16),int(rgb[2:4],16),int(rgb[4:6],16)))
if len(stops)!=4:raise ValueError("Wave gradient count")
remove(find(root,"pitch-spectrum"),lambda c:c.tag in (tag("text"),tag("circle"),tag("path")))
ticks=[]
for dial in ("speed","amount","sustain"):
    g=find(root,dial+"-dial");a=[]
    remove(g,lambda c:c.tag==tag("circle") and float(c.get("r","0"))<4)
    for p in list(g):
        if p.tag!=tag("path"):continue
        nums=re.findall(r"-?\d+(?:\.\d+)?",p.get("d",""))
        if len(nums)!=4:raise ValueError("Unexpected tick geometry")
        a.append((*map(float,nums),float(p.get("stroke-width"))));p.set("stroke","#4b4555")
    if len(a) not in (82,66):raise ValueError("Tick count")
    ticks.append((dial,a));remove(g,lambda c:c.get("id")==dial+"-dial-digital-value")
mode=find(root,"mode-and-heatmap")
remove(mode,lambda c:(c.tag==tag("rect") and (c.get("y")=="506" or (float(c.get("x","0"))>=365 and 497<=float(c.get("y","0"))<=532))) or (c.tag==tag("text") and c.text in ("Off","Short","Mid","Long")))
scale=find(root,"scale-editor")
remove(scale,lambda c:c.get("id","").startswith(("white-","black-")) or (c.tag==tag("text") and c.text in ("E","ROOT NOTE","Audition")) or (c.tag==tag("rect") and c.get("x")=="923") or (c.tag==tag("path") and c.get("d","").startswith("M943 649")))
text(scale,982,586,"SCALE MASK",10,"#b0a5bc","middle");text(scale,982,658,"Manual notes",12,"#aaa3b7","middle")
for ident,x,y,oldx in [("white-C",0,720,23),("white-F",124,720,395),("white-E",248,720,271),("black-1",372,720,111),("black-4",444,720,483)]:
    part=copy.deepcopy(find(source,ident));remove(part,lambda c:c.tag==tag("text"));part.attrib.pop("id",None);part.set("transform",f"translate({x-oldx} {y-570})");root.append(part)
glyphs=["abcdef","bc","abdeg","abcdg","bcfg","acdfg","acdefg","abc","abcdefg","abcdfg","g"]
digit=find(source,"speed-dial-digit-0")
# Compile the original seven-segment polygons for native DPI rendering.
digit_segments={}
for p in digit:
    name=p.get("id")[-1]
    tokens=re.findall(r"[MLHVZ]|-?\d+(?:\.\d+)?",p.get("d",""))
    if "".join(tokens)!=re.sub(r"\s","",p.get("d","")):raise ValueError("Unexpected digit polygon")
    points=[];x=y=0.;i=0
    while i<len(tokens):
        command=tokens[i];i+=1
        if command in ("M","L"):x,y=map(float,tokens[i:i+2]);i+=2
        elif command=="H":x=float(tokens[i]);i+=1
        elif command=="V":y=float(tokens[i]);i+=1
        elif command=="Z":break
        else:raise ValueError("Digit command")
        points.append((x,y))
    if not 3<=len(points)<=6:raise ValueError("Digit point count")
    digit_segments[name]=points
if set(digit_segments)!=set("abcdefg"):raise ValueError("Digit segments")
# Draw every remaining static caption with native device-resolution text.
# They are direct children in the master; sprite groups have no text.
labels=[]
for group in root:
    if group.tag!=tag("g"):continue
    for t in list(group):
        if t.tag!=tag("text"):continue
        if t.get("transform"):raise ValueError("Unexpected static text transform")
        color=t.get("fill","#c9c3d1")
        if not re.fullmatch(r"#[0-9a-fA-F]{6}",color):raise ValueError("Unexpected static caption color")
        size=float(t.get("font-size","13"))
        labels.append((t.text or "",float(t.get("x","0")),float(t.get("y","0")),size,int(color[1:],16),{"start":0,"middle":1,"end":2}[t.get("text-anchor","start")],int(t.get("font-weight","500"))>=600))
        group.remove(t)
E.ElementTree(root).write(target/"atlas.svg",encoding="utf-8",xml_declaration=True)
with (target/"ui_ticks.hpp").open("w",encoding="utf-8") as out:
    out.write("#pragma once\nnamespace antivals::ui {\nstruct Tick{float x1,y1,x2,y2,width;};\n")
    for name,values in ticks:
        out.write(f"inline constexpr Tick {name}Ticks[]={{\n")
        for row in values:out.write("{"+",".join(f"{v:.4f}f" for v in row)+"},\n")
        out.write("};\n")
    out.write("struct StaticCaption{const wchar_t* text;float x,y,size;unsigned rgb,anchor;bool bold;};\ninline constexpr StaticCaption staticCaptions[]={\n")
    for value,x,y,size,rgb,anchor,bold in labels:
        out.write("{L"+json.dumps(value,ensure_ascii=True)+f",{x:.3f}f,{y:.3f}f,{size:.3f}f,0x{rgb:06x}u,"+str(anchor)+","+str(bold).lower()+"},\n")
    out.write("};\n")
    out.write("struct DigitSegment{unsigned count;float points[6][2];};\ninline constexpr DigitSegment digitSegments[]={\n")
    for name in "abcdefg":
        pts=digit_segments[name]
        out.write("{"+str(len(pts))+",{"+",".join("{"+f"{x:.3f}f,{y:.3f}f"+"}" for x,y in pts)+"}},\n")
    out.write("};\ninline constexpr unsigned digitMasks[]={"+",".join(str(sum(1<<(ord(c)-ord("a")) for c in active)) for active in glyphs)+"};\n")
    out.write("struct RibbonVertex{float x,y;};\nstruct RibbonCurve{float width,opacity;RibbonVertex points[161];};\ninline constexpr RibbonCurve masterRibbon[]={\n")
    for width,opacity,pts in ribbon:
        out.write("{"+f"{width:.4f}f,{opacity:.6f}f"+",{"+",".join("{"+f"{x:.2f}f,{y:.2f}f"+"}" for x,y in pts)+"}},\n")
    out.write("};\nstruct RibbonStop{float position;unsigned r,g,b;};\ninline constexpr RibbonStop masterRibbonStops[]={\n")
    # Preserve Figma gradient stop positions, but raise saturation and
    # contrast for compact-scale dynamic strokes. No baked audio traces.
    aurora=((85,233,255),(166,184,255),(194,111,255),(255,133,207))
    for (pos,_,_,_),(r,g,b) in zip(stops,aurora):out.write("{"+f"{pos:.4f}f,{r},{g},{b}"+"},\n")
    out.write("};\n}\n")
