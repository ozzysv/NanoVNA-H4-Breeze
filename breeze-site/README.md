# Breeze · Інструкції та демо

## Перше встановлення через браузер

1. Розпакуйте ZIP. На GitHub відкрийте репозиторій ozzysv/NanoVNA-H4-Breeze, виберіть гілку gh-pages. Переконайтеся, що бачите старий index.html у корені. Залиште його на місці для повернення до попередньої версії.
2. У корені виберіть Add file → Upload files. Перетягніть папку breeze-site повністю. Перед комітом перевірте шлях breeze-site/index.html та наявність 57 PNG у breeze-site/guide/images. Збережіть у gh-pages.
3. У Settings → Pages → Build and deployment → Source виберіть GitHub Actions. Потрібні права на керування Pages та дозволені Actions. Якщо середовище github-pages обмежує гілки, перевірте, що gh-pages дозволена.
4. Поверніться в Code → gh-pages → Add file → Create new file. Введіть точне ім’я .github/workflows/breeze-pages.yml разом з обома каталогами. Відкрийте файл із такою назвою в текстовому редакторі з розпакованого архіву та вставте весь текст зі збереженням відступів. Якщо .github прихована, відкрийте окремий файл breeze-pages.yml з чату. Зробіть коміт у gh-pages. Цей коміт запускає першу збірку.
5. Перегляньте Actions → Breeze site and manuals. Дочекайтеся зелених build і deploy. Перевірте на сайті User Guide та PDF українською й англійською. Якщо запуск не з’явився, перевірте гілку, шлях workflow і дозволи Actions. Повторний запуск можливий через Re-run jobs або новий коміт у breeze-site.
6. Для повернення до старого демо вимкніть workflow у Actions, тоді виберіть у Settings → Pages пункт Deploy from a branch, gh-pages, / (root). Старий index.html використовує PDF із main.

## Подальші зміни

- Редагуйте текст у breeze-site/guide/uk.html, тоді переносьте його до en.html. Переклад виконує редактор. Для спільної публікації змін завантажуйте обидва файли одним комітом. Вказуйте номер інструкції у guide/version.txt. Номер прошивки 0.9.0-0066 відповідає поточному змісту, змінюйте його окремо зі зміною документації та демо.
- Зберігайте нумерацію section id, h1 для розділів і h2 для підрозділів. Під час перестановки чи додавання розділів перевірте пов’язані посилання helpMode у breeze-site/index.html. Зображення спільні, використовуйте відносний шлях images/NN.png у двох мовах і наявну структуру button.shot. Зберігайте PNG розміром 480×320.
- Сайт формується з breeze-site/index.html. Після переходу на Actions кореневий index.html залишається резервною версією. Каталог dist і guide.js генерує скрипт. Не редагуйте їх вручну.
- PDF публікуються разом із сайтом за адресами pdf/Breeze-H4-UA.pdf і pdf/Breeze-H4-EN.pdf відносно демо. Копії в main/doc/breeze/instruction залишаються окремими. Workflow не має права змінювати гілки.
- Якщо перевірки зупинять нову збірку, перегляньте помилку build у вкладці Actions. Етап deploy залежить від успішного build.

## Локальна перевірка

З папки breeze-site на Ubuntu з Liberation Sans, Pango та Python 3.12 виконайте команди нижче. Для переліку системних пакетів дивіться workflow.

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python build.py
python -m http.server 8000 --directory dist
```

Відкрийте http://localhost:8000/ у браузері.
