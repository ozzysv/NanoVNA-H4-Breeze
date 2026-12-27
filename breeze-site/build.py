"""Build the static site and both PDFs together. Run from breeze-site."""
from pathlib import Path
import base64, json, html, re, shutil
import fitz
from bs4 import BeautifulSoup
from weasyprint import HTML

dist=Path('dist')
guide=Path('guide')
edition_number=(guide/'version.txt').read_text().strip()
assert re.fullmatch(r'\d+(\.\d+)+',edition_number)
editions={'uk':(guide/'version-uk.txt').read_text().strip(),'en':edition_number,'de':edition_number}
firmwares={'uk':'0.9.6-0107','en':'0.9.0-0066','de':'0.9.0-0066'}
(dist/'pdf').mkdir(parents=True,exist_ok=True)
books={}
files=sorted((guide/'images').glob('*.png'))
images=['data:image/png;base64,'+base64.b64encode(f.read_bytes()).decode() for f in files]
def read_book(lang):
    doc=BeautifulSoup((guide/f'{lang}.html').read_text(),'html.parser')
    sections=[]
    chapter=-1
    for i,sec in enumerate(doc.select('section')):
        assert sec['id']==f's{i}', (lang,i)
        title=sec.find(['h1','h2']).extract()
        main=title.name=='h1'
        chapter+=main
        assert chapter>=0
        for button in sec.select('.shot'):
            shot=files.index(guide/button.img['src'])
            button['data-shot']=str(shot)
            del button.img['src']
        sections.append(dict(title=title.text,main=main,ch=chapter,html=sec.decode_contents().strip()))
    return sections

def structure(book):
    return [(s['ch'],s['main'],re.findall(r'data-shot="(\d+)"',s['html'])) for s in book]

for lang in ('uk','en','de'):
    books[lang]=read_book(lang)
assert structure(books['en'])==structure(books['de']), 'Check EN/DE alignment'
assert [[(s['ch'],s['main']) for s in books[l]] for l in ('en','de')]==[[(s['ch'],s['main']) for s in books['uk']]]*2, 'Check chapter and section alignment'
assert len(books['uk'])>=99, 'Check demo help links'
(dist/'index.html').write_text(Path('index.html').read_text().replace('@VERSION@',edition_number))
shutil.copy2('demo-data.js',dist/'demo-data.js')
shutil.copytree('demo-assets',dist/'demo-assets',dirs_exist_ok=True)
shutil.copy2('themes.ini',dist/'themes.ini')
shutil.copytree(guide/'images',dist/'images',dirs_exist_ok=True)
payload=dict(books=books,editions=editions,firmware=firmwares,pictures=['images/'+f.name for f in files])
(dist/'guide.js').write_text('window.breezeGuide='+json.dumps(payload,ensure_ascii=False)+';\n')
css="""
@page{size:A4;margin:21mm 18mm 22mm;
@top-left{content:element(top)}
@top-right{content:"NanoVNA-H4   /   0.9.0-0066";font:9pt 'Liberation Sans';color:#56667a}
@bottom-center{content:"PAGE " counter(page) " OF " counter(pages);font:9pt 'Liberation Sans';color:#56667a}}
@page:first{@top-left{content:none}@top-right{content:none}@bottom-center{content:none}}
body{margin:0;color:#202735;font:11.4pt/1.32 'Liberation Sans';overflow-wrap:anywhere}
header{position:running(top);font-size:9pt;font-weight:bold}
h1,h2,h3,b,strong,a,.cover,pre{color:#193966}
a{text-decoration:none}p{margin:0 0 7pt;widows:2;orphans:2}
.cover{text-align:center;padding-top:33mm}
.cover b{font-size:26pt;display:block;margin-bottom:12pt}
.cover div{margin:45mm 0 78mm;font-size:12pt;line-height:1.75;color:#202735}
nav,h1{break-before:page}
nav a{display:block;font-size:11pt;line-height:1.48;break-inside:avoid}
nav a:after{content:leader('.') target-counter(attr(href),page)}
nav .sub{padding-left:14pt;font-size:10pt}
nav .major{font-weight:bold;break-after:avoid;margin-top:5pt}
h1,h2,h3{break-after:avoid;break-inside:avoid;margin:12pt 0 7pt;line-height:1.22}
h1{font-size:19pt;border-bottom:1.7pt solid;padding-bottom:5pt;margin-top:0}
h2{font-size:15pt}h3{font-size:12pt;bookmark-level:none}
.warn,pre{break-inside:avoid;padding:7pt;margin:8pt 0;border:.65pt solid #605843;background:#fff2cb;color:#a0311c;font:bold 10.5pt/1.32 'Liberation Sans'}
.warn strong{color:inherit}
pre{background:#eff3f8;border-color:#8193a6;color:#193966;white-space:pre-wrap;font:9.6pt 'Liberation Mono'}
table{table-layout:fixed;border-collapse:collapse;width:100%;margin:8pt 0;font-size:10.4pt;line-height:1.25}
th,td{border:.65pt solid #333d49;text-align:left;padding:4pt;vertical-align:top}
th{background:#dae5f4;color:#193966}tr,thead,figure{break-inside:avoid}
figure{margin:10pt auto;text-align:center;line-height:0}img{width:128mm;max-width:100%}
figure:has(+p){break-after:avoid}
"""
def render(lang):
 ua=lang=='uk'
 name,device,version,fw,edition,toc=('Посібник користувача','Векторний аналізатор кіл','Версія інструкції','Версія прошивки','УКРАЇНСЬКЕ ВИДАННЯ','Зміст') if ua else ('User Guide','Vector Network Analyzer','User guide version','Firmware version','ENGLISH EDITION','Contents')
 style=css.replace('PAGE','Сторінка' if ua else 'Page').replace(' OF ',' з ' if ua else ' of ')
 if lang=='de':
    name,device,version,fw,edition,toc=('Benutzerhandbuch','Vektorieller Netzwerkanalysator','Handbuchversion','Firmwareversion','DEUTSCHE AUSGABE','Inhalt')
    style=css.replace('PAGE','Seite').replace(' OF ',' von ')
 style=style.replace("0.9.0-0066",firmwares[lang])
 out=f"""<html lang="{lang}"><meta charset="utf-8"><title>NanoVNA-H4 Breeze • {name} @VERSION@</title><style>{style}</style>
 <header><a href="#toc">Breeze / @VERSION@  •  {toc}</a></header>
 <div class="cover"><b>Breeze • {name}</b><span style="font-size:15pt">NanoVNA-H4 · {device}</span>
 <div><strong style="font-size:16pt">{version} @VERSION@</strong><br>{fw} {firmwares[lang]}<br><small>ozzysv/NanoVNA-H4-Breeze · STM32F303</small></div><strong>{edition}</strong></div>
 <nav id="toc"><h1>{toc}</h1>"""
 body=''
 for i,sec in enumerate(books[lang]):
  h,c=('h1','major') if sec['main'] else ('h2','sub')
  title=html.escape(sec['title'])
  out+=f'<a class="{c}" href="#s{i}">{title}</a>'
  soup=BeautifulSoup(sec['html'],'html.parser')
  for button in soup.select('.shot'):
   fig=soup.new_tag('figure')
   fig.append(soup.new_tag('img',src=images[int(button['data-shot'])],alt=sec['title']))
   button.replace_with(fig)
  for table in soup.select('table'):
   if table.th:
    cols=table.tr.find_all("th")
    if len(cols)==2:cols[0]["style"]="width:33%"
    if len(cols)==3:cols[0]["style"]="width:24%"
    head=soup.new_tag('thead')
    head.append(table.tr.extract())
    table.insert(0,head)
  body+=f'<{h} id="s{i}">{title}</{h}>'+str(soup)
 dest=dist/'pdf'/('Breeze-H4-'+('UA' if ua else lang.upper())+'.pdf')
 HTML(string=(out+'</nav>'+body+'</html>').replace('@VERSION@',editions[lang])).write_pdf(dest)
 return dest

def check(lang,path):
    with fitz.open(path) as pdf:
        toc=pdf.get_toc()
        assert len(toc)==1+len(books[lang])
        assert sum(len(p.get_image_info()) for p in pdf)==sum(s['html'].count('data-shot=') for s in books[lang])
        clean=lambda t: re.sub(r'\s','',t)
        pages=[clean(p.get_text()) for p in pdf]
        for sec,(_,title,n) in zip(books[lang],toc[1:]):
            assert clean(sec['title'])==clean(title) and clean(title) in pages[n-1],title
            for node in BeautifulSoup(sec['html'],'html.parser').select('tr,.warn'):
                assert any(clean(node.text) in t for t in pages),node.text
        links={a.get('page',-1)+1 for i in range(1,toc[1][2]-1) for a in pdf[i].get_links()}
        assert all(n in links for _,_,n in toc[1:])
        assert all(46<w[0] and w[2]<549 for p in pdf for w in p.get_text('words'))
        print(path,len(pdf),'pages checked')
for language in books:
    check(language,render(language))
