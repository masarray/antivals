const fs=require("node:fs"),path=require("node:path");
const [dir,packageRoot]=process.argv.slice(2);
const {Resvg}=require(path.resolve(packageRoot,"node_modules/@resvg/resvg-js"));
const png=new Resvg(fs.readFileSync(path.join(dir,"atlas.svg")),{font:{loadSystemFonts:true,defaultFontFamily:"Segoe UI"}}).render();
if(png.width!==1080||png.height!==900)throw Error("Atlas dimensions");
fs.writeFileSync(path.join(dir,"atlas.png"),png.asPng());
