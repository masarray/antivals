"""Build-time derive native atlas from canonical SVG, preserving master."""
import copy, pathlib, re, sys, xml.etree.ElementTree as E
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
header=find(root,"header")
for c in list(header):
    x=float(c.get("x","-1"))
    if c.get("id","") in ("undo-icon","redo-icon","preset-chevron") or (c.tag==tag("rect") and x in (711,713)) or (c.tag==tag("text") and x in (475,731,768,897,1019.5)) or c.tag==tag("circle"):header.remove(c)
node(header,"rect",x=260,y=14,width=90,height=33,rx=8,fill="#17151e",stroke="#423b4b",stroke_width=".8")
node(header,"path",d="M332 28 L337 33 L342 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")
text(header,475,35,"Scale preset",13,anchor="middle")
node(header,"path",d="M579 28 L584 33 L589 28",fill="none",stroke="#bfb5ce",stroke_width="1.5",stroke_linecap="round")

setup=find(root,"musical-setup")
remove(setup,lambda c:c.tag==tag("text") and c.get("y")=="106")
remove(setup,lambda c:c.get("id") in ("setup-chevron-0","setup-chevron-1","setup-chevron-3"))
text(setup,33,106,"Auto · 70–1000 Hz",13,"#aaa3b7");text(setup,254,106,"Mask",13,"#aaa3b7");text(setup,537,106,"Lab · 32 ms",13,"#dcd5ec")
remove(find(root,"pitch-spectrum"),lambda c:c.tag in (tag("text"),tag("circle")))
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
for i,active in enumerate(glyphs):
    g=copy.deepcopy(digit);g.attrib.pop("id",None);g.set("transform",f"translate({i*24+2} 850)")
    for p in g:
        seg=p.attrib.pop("id")[-1];p.set("fill","#f2edf5" if seg in active else "#3a3542");p.set("opacity","1" if seg in active else ".68")
    root.append(g)
E.ElementTree(root).write(target/"atlas.svg",encoding="utf-8",xml_declaration=True)
with (target/"ui_ticks.hpp").open("w",encoding="utf-8") as out:
    out.write("#pragma once\nnamespace antivals::ui {\nstruct Tick{float x1,y1,x2,y2,width;};\n")
    for name,values in ticks:
        out.write(f"inline constexpr Tick {name}Ticks[]={{\n")
        for row in values:out.write("{"+",".join(f"{v:.4f}f" for v in row)+"},\n")
        out.write("};\n")
    out.write("}\n")
