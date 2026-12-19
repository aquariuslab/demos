"""Build the Fluid child for apex/assemble.py using the shared site toolchain."""
from pathlib import Path
from hashlib import sha256
import os, subprocess, shutil, tempfile, sys
here=Path(__file__).resolve().parent
os.chdir(here)
esbuild=here.parent/'aquarius-website/apex/node_modules/.bin/esbuild'
prebuilt='--prebuilt' in sys.argv
if not prebuilt:
 subprocess.run(['bash','native/build.sh'],check=True)
def bundle(name):
 return subprocess.check_output([esbuild,'src/'+name,'--bundle','--external:/fonts/*','--target=es2022','--minify','--legal-comments=none'])
with tempfile.TemporaryDirectory(dir=here) as tmp:
 out=Path(tmp)/'dist'
 shutil.copytree('public',out)
 (out/'assets').mkdir()
 (out/'space').mkdir()
 def asset(kind,ext,data):
  key='assets/'+kind+'-'+sha256(data).hexdigest()[:16]+'.'+ext
  (out/key).write_bytes(data)
  print(key,len(data))
  return key
 code=Path('public/fluid.wasm' if prebuilt else 'native/fluid.wasm').read_bytes()
 (out/'fluid.wasm').unlink(missing_ok=True)
 (out/'space/fluid.wasm').write_bytes(code)
 page=Path('index.html').read_text()
 css=bundle('styles.css').decode().replace('/fonts/budmax-058.woff2','./fonts/budmax-058.woff2')
 preview=''
 for pic in sorted((out/'og').glob('*.png')):
  preview=f'<meta property="og:image" content="https://fluid.aquariuslab.org/og/{pic.name}">\n<meta property="og:image:alt" content="water breaks over a sloping stone and a round pillar."><meta property="og:image:width" content="1200"><meta property="og:image:height" content="630"><meta name="twitter:image" content="https://fluid.aquariuslab.org/og/{pic.name}">'
 for key,value in dict(MACHINE=asset('fluid','wasm',code),WORKER=asset('step','js',bundle('step.js')),MAIN=asset('index','js',bundle('main.js')),CSS=css,PREVIEW=preview).items():
  assert '@'+key+'@' in page
  page=page.replace('@'+key+'@',value)
 (out/'index.html').write_text(page)
 if Path('dist').exists():shutil.rmtree('dist')
 out.rename('dist')
