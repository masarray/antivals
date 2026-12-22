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
    "dialface":("#242b32","#0b0d10","#030405"),
    "pill":("#393443","#1e1b26"),
}.items():relight_gradient(ident,colors)
relight_gradient("key-enabled-v4",("#a89fc2","#e0d0ff","#c5a5ff","#9d72fa","#8055d9"))
relight_gradient("key-detected-v4",("#7ebdbb","#e4fff6","#73f6d6","#2acbc0","#158f9c"))
relight_gradient("black-enabled-v4",("#a98bea","#7855b4","#513a82","#2b203f"))
defs=root.find(tag("defs"))
pitchLayer=find(root,"pitch-spectrum")
# Match the approved Figma 47:16 optical backlight exactly. The legacy
# nested halo and three extra colored washes made native glass too purple.
remove(pitchLayer,lambda c:c.tag==tag("ellipse"))
grad=node(defs,"radialGradient",id="aurora-violet",cx=".5",cy=".5",r=".5")
for pos,col,op in ((0,"#7060a7",".28"),(.55,"#4e3e80",".13"),(1,"#342949","0")):
    node(grad,"stop",offset=pos,stop_color=col,stop_opacity=op)
pitchLayer.insert(0,E.Element(tag("ellipse"),{"cx":"540","cy":"292","rx":"250","ry":"158","fill":"url(#aurora-violet)","opacity":".30"}))
# Static optical glass: contact shadows, chrome rim, directional reflection;
# no per-frame blur or shape work in the renderer.
def glass_gradient(ident, stops, radial=False):
    grad=node(defs,"radialGradient" if radial else "linearGradient",id=ident,
        **({"cx":".40","cy":".15","r":".8"} if radial else {"x1":"0","y1":"0","x2":"0","y2":"1"}))
    for pos,col,opacity in stops:node(grad,"stop",offset=pos,stop_color=col,stop_opacity=opacity)
    return grad
glass_gradient("glass-specular",[(0,"#a9bdd0",".25"),(.24,"#737e8a",".08"),(.55,"#29333e",".015"),(1,"#0a0b0d","0")])
glass_gradient("lcd-glass",[(0,"#20262d","1"),(.10,"#0b0d11","1"),(.55,"#030406","1"),(1,"#090b0e","1")])
glass_gradient("lcd-rim",[(0,"#06070a","1"),(.62,"#14171a","1"),(1,"#30363d","1")])
# Full-width black optical glass behind both raised X-shaped modules.
# Preserve waveform/knob geometry and cache all material relief in the atlas.
for x,y,w,h,r,fill in reversed([(12,127,1056,342,23,"url(#lcd-rim)"),(17,132,1046,332,19,"url(#lcd-glass)")]):
    pitchLayer.insert(0,E.Element(tag("rect"),{"x":str(x),"y":str(y),"width":str(w),"height":str(h),"rx":str(r),"fill":fill}))
wings=find(root,"x-panels")
root.remove(pitchLayer)
root.insert(list(root).index(wings),pitchLayer)
# Reuse actual authored panel paths for static diffuse/contact shadow; no
# live filter or additional render passes. Paint behind both original faces.
wing_group=next(c for c in wings if c.tag==tag("g"))
faces=[c for c in wing_group if c.tag==tag("path")]
if len(faces)!=2:raise ValueError("Unexpected X-panel geometry")
for offset,width,opacity in ((4,12,.17),(3,7,.25),(2,3,.48)):
    for face in faces:
        shadow=E.Element(tag("path"),{"d":face.get("d"),"transform":f"translate(0 {offset})",
            "fill":"#000000","stroke":"#000000","stroke-linejoin":"round",
            "stroke-width":str(width),"opacity":str(opacity)})
        wing_group.insert(list(wing_group).index(faces[0]),shadow)
# Retain the luminous wave; dial down broad atmosphere on black glass.
for c in list(pitchLayer):
    if c.tag==tag("ellipse"):c.set("opacity",".30")
# Exact editable Figma texture artwork. Three pre-baked micrograin surfaces on the
# graphite wings and exposed piano body; never on the optical glass or keys.
brush=E.parse(master.with_name("brushed-graphite.svg")).getroot()
grain=E.Element(tag("g"),{"id":"brushed-graphite","opacity":".55"})
for grad in brush.find(tag("defs")):
    if grad.tag!=tag("linearGradient"):raise ValueError("unexpected satin gradient")
    defs.append(copy.deepcopy(grad))
for shape in brush:
    if shape.tag==tag("defs"):continue
    if shape.tag not in (tag("path"),tag("rect")):raise ValueError("unexpected brushed metal artwork")
    grain.append(copy.deepcopy(shape))
root.insert(list(root).index(wings)+1,grain)
for dial in ("speed","amount","sustain"):
    g=find(root,dial+"-dial")
    cap=[c for c in g if c.tag==tag("circle")][:4]
    for c in cap[1:]:c.set("cy",cap[1].get("cy"))
    cx,cy,rr=(float(cap[-1].get(k)) for k in ("cx","cy","r"))
    cap[0].set("fill","#050608")
    cap[2].set("fill","#131920")
    # Same physical center for glass and tick ring; only the cast shadow offsets.
    g.insert(4,E.Element(tag("circle"),{"cx":str(cx),"cy":str(cy),"r":str(rr-1),"fill":"url(#glass-specular)"}))

header=find(root,"header")
for c in list(header):
    x=float(c.get("x","-1"))
    if c.get("id","") in ("undo-icon","redo-icon","preset-chevron") or (c.tag==tag("rect") and x in (711,713,978)) or (c.tag==tag("text") and x in (475,731,768,897,1019.5)) or c.tag==tag("circle"):header.remove(c)
node(header,"rect",x=260,y=10,width=100,height=40,rx=8,fill="#17151e",stroke="#423b4b",stroke_width=".8")
node(header,"path",d="M342 28 L347 33 L352 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")

node(header,"path",d="M579 28 L584 33 L589 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")

setup=find(root,"musical-setup")
remove(setup,lambda c:c.tag==tag("text") and c.get("y")=="106")
remove(setup,lambda c:c.get("id") in ("setup-chevron-0","setup-chevron-3"))
text(setup,33,106,"Auto · 70–1000 Hz",16,"#e2ddeb")
# Clear type hierarchy at the 75% host size; static artwork stays cached.
for r in header:
    if r.tag==tag("rect") and r.get("x")=="363":
        r.set("x","373");r.set("width","230");r.set("y","10");r.set("height","40");r.set("rx","18")
for r in setup:
    if r.tag==tag("rect"):
        r.set("y","83");r.set("height","36");r.set("rx","8")
    if r.tag==tag("text") and r.get("y")=="81":
        r.set("y","75");r.set("font-size","14");r.set("fill","#d5cede")
# Recess read-only status fields; raised, lit faces for real actions.
control=node(defs,"linearGradient",id="aurora-control",x1="0",y1="0",x2="0",y2="1")
node(control,"stop",offset="0",stop_color="#373240")
node(control,"stop",offset=".45",stop_color="#292632")
node(control,"stop",offset="1",stop_color="#1c1924")
for g in (header,setup):
    for r in g:
        if r.tag!=tag("rect"):continue
        x=float(r.get("x","0"))
        if x in (260,373,978,243,364,726,879):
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
dials={"speed":(139,293,1.24,139,293),"amount":(941,204,1.65,941,293)}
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
    if dial in dials:
        cx,cy,zoom,dx,dy=dials[dial]
        g.set("transform",f"translate({dx} {dy}) scale({zoom}) translate({-cx} {-cy})")
        ticks[-1]=(dial,[(dx+(x1-cx)*zoom,dy+(y1-cy)*zoom,dx+(x2-cx)*zoom,dy+(y2-cy)*zoom,w*zoom) for x1,y1,x2,y2,w in a])
    else:
        root.remove(g) # Sustain remains a fully editable Advanced parameter.
mode=find(root,"mode-and-heatmap")
remove(mode,lambda c:(c.tag==tag("rect") and (c.get("y")=="506" or (float(c.get("x","0"))>=365 and 497<=float(c.get("y","0"))<=532))) or (c.tag==tag("text") and c.text in ("Off","Short","Mid","Long")))
for c in mode:
    if c.tag==tag("rect") and c.get("x")=="22" and c.get("y")=="504":
        c.set("y","501");c.set("height","36");c.set("rx","18")
    if c.tag==tag("text") and c.text in ("NOTE STABILIZER","IN","OUT"):
        c.set("font-size","13");c.set("fill","#d5cede")
scale=find(root,"scale-editor")
for c in scale:
    if c.tag==tag("text") and c.text=="Reset":
        c.set("font-size","15");c.set("fill","#e8e3ef")
remove(scale,lambda c:c.get("id","").startswith(("white-","black-")) or (c.tag==tag("text") and c.text in ("E","ROOT NOTE","Audition","Scale")) or (c.tag==tag("rect") and c.get("x")=="923") or (c.tag==tag("path") and c.get("d","").startswith("M943 649")))
# Same glossy LCD material as the main display. Dynamic key/scale labels are
# drawn from accepted presentation state (not baked note counts).
summary=next(c for c in scale if c.tag==tag("rect") and c.get("x")=="906" and c.get("y")=="570")
summary.set("fill","url(#lcd-glass)")
summary.attrib.pop("stroke",None)
summary.attrib.pop("stroke-width",None)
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
        x,y=float(t.get("x","0")),float(t.get("y","0"))
        ident=group.get("id","")
        if ident.endswith("-dial") and ident[:-5] in dials:
            cx,cy,zoom,dx,dy=dials[ident[:-5]]
            x,y=dx+(x-cx)*zoom,dy+(y-cy)*zoom
            size*=min(zoom,1.36)
        labels.append((t.text or "",x,y,size,int(color[1:],16),{"start":0,"middle":1,"end":2}[t.get("text-anchor","start")],int(t.get("font-weight","500"))>=600))
        group.remove(t)
# Exact Doto Black glyph outlines derived from the existing licensed
# ArSonMix font (weight 900, blob cecf379275ab521274d5fb5e63076ca5518370bf).
# Build-time vector paths in otherwise unused atlas strip; no OS font install.
glyph_path=master.with_name("doto-black-digit-paths.json")
doto=json.loads(glyph_path.read_text())
if len(doto)!=11:raise ValueError("Doto digits")
for i,glyph in enumerate(doto):
    # All digits share the same advance and bounding width; minus aligns to
    # the same baseline, not the bounding-box center of its own shape.
    group=node(root,"g",transform=f"translate({i*52+26} 870) scale(.065 -.065) translate(-250 -350)")
    node(group,"path",d=glyph["d"],fill="#a995ff",stroke="#b6a1ff",stroke_width=70,stroke_opacity=".24",stroke_linejoin="round")
    node(group,"path",d=glyph["d"],fill="#ddbaff",stroke="#d6baff",stroke_width=28,stroke_opacity=".50",stroke_linejoin="round")
    node(group,"path",d=glyph["d"],fill="#fff9ff")

# Doto Black glyphs from the same exact canonical font as the digits.
# Only unused atlas cells are occupied; no bigger bitmap or runtime font load.
display=json.loads(master.with_name("doto-black-display-paths.json").read_text())
if "".join(g["char"] for g in display)!="ABCDEFGHILMNORSTU#bm/":raise ValueError("Doto display glyphs")
for i,glyph in enumerate(display):
    x,y=(520+i%10*52,720+i//10*60) if i<20 else (572,840)
    group=node(root,"g",transform=f"translate({x+26} {y+30}) scale(.065 -.065) translate(-250 -350)")
    node(group,"path",d=glyph["d"],fill="#5ce9ff",stroke="#65ddff",stroke_width=70,stroke_opacity=".25",stroke_linejoin="round")
    node(group,"path",d=glyph["d"],fill="#b8ffff",stroke="#a9faff",stroke_width=28,stroke_opacity=".50",stroke_linejoin="round")
    node(group,"path",d=glyph["d"],fill="#efffff")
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
