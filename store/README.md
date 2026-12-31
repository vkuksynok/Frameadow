# Матеріали для Microsoft Store

Усе для публікації у Partner Center: пакунок MSIX, тексти, знімки й лого.

| Файл чи папка | Що це | Куди |
|---|---|---|
| `Frameadow_1.1.0.0_x64.msix` | пакунок із програмою | Packages |
| `package/submission.txt` | пояснення для `runFullTrust` і нотатки для перевірки, англійською | Submission options |
| `package/` | маніфест пакунка, його рядки сімома мовами й скрипт, що все збирає | у Store не завантажується |
| `texts/<мова>.txt` | короткий і повний опис, переваги, пошукові терміни, підписи до знімків | Store listings → потрібна мова; назви розділів у файлі збігаються з назвами полів |
| `screenshots/<мова>/` | 8 знімків програми, 1920 × 1080, пронумеровані в порядку показу | Screenshots → Desktop |
| `logos/listing/` | значок 300 × 300, широкий банер, плакат, квадратна обкладинка | Store logos; банер — Windows 10 or Windows 11 and Xbox image (16:9 Super hero art) |
| `logos/package/Assets/` | значки програми, плитки й заставка в усіх масштабах | папка `Assets` пакунка MSIX |
| `logos/icon-1024.png` | великий значок для сайту чи преси | — |
| `pictures/` | пейзажі, які видно на знімках | у Store не потрібні |

Мови: `en-us`, `uk-ua`, `de-de`, `es-es`, `fr-fr`, `pt-br`, `ja-jp`.

## Пакунок

```powershell
.\build.cmd msix
```

Команда збирає програму, проганяє всі тести й лише тоді робить пакунок. Версія береться з `CMakeLists.txt`; четверте
число Store лишає собі, тож воно завжди 0. Для оновлення версію треба збільшити.

**Перед першим завантаженням:**

1. У Partner Center зарезервуйте назву **Frameadow**.
2. Відкрийте **Product management → View app identity details** і порівняйте `Package/Identity/Name` та
   `Package/Identity/Publisher` з рядком `<Identity …>` у `package/AppxManifest.xml`. `Publisher` узято з установленого
   MarkPad++, він спільний для всіх ваших програм. `Name` (`26719VolodymyrKuksynok.Frameadow`) складено за тим самим
   зразком, тож це припущення: якщо Partner Center показує інше, виправте маніфест і зберіть пакунок ще раз.
3. Завантажте `.msix` на сторінці **Packages**. Підписувати його не треба: Store підписує пакунки сам. З тієї ж
   причини файл не встановиться подвійним клацанням.

## На що зважати

- **«Що нового»** для першої публікації треба лишити порожнім, тому такого тексту тут немає.
- **Значок 300 × 300** Microsoft настійно радить додати. Плакат і обкладинка стосуються насамперед ігор: для
  програми їх можна не завантажувати. На широкому банері за правилами не може бути тексту, тож назви там немає.
- **Типи файлів** у пакунку оголошує маніфест (`uap:FileTypeAssociation`). Програма, встановлена зі Store, не
  записує їх у реєстр сама; кнопка в настройках лише відкриває «Програми за промовчанням». Тест
  `packageDeclaresTheFormats` стежить, щоб маніфест не відставав від програми.
- **Настройки й альбоми** програма зі Store тримає у власній папці
  (`%LOCALAPPDATA%\Packages\…\LocalState`), окремо від копії, запущеної з `dist`. Windows стирає їх разом із програмою;
  самих фото це не стосується.
- **Конфіденційність.** Програма нічого не збирає й не надсилає. Єдиний вихід в інтернет — посилання «Показати на
  карті»: воно відкриває в браузері openstreetmap.org із координатами фото, і лише після клацання.

## Звідки взялися картинки

Пейзажі намальовано програмно (`pictures/landscapes.html`), тож прав третіх осіб на них немає. Номер у назві файлу
відповідає параметру `s` цієї сторінки.

Знімки робить сама програма, усіма мовами за один запуск:

```powershell
$env:PATH = "C:\Qt\6.12.0\msvc2022_64\bin;$env:PATH"; $env:QT_SCALE_FACTOR = "1.5"; $env:FRAMEADOW_STORE = "C:\src\imageView\store"; .\build\tst_ui.exe storeScreenshots
```

Екран має бути не менший за 1920 × 1080 з масштабом 100 %. Під час знімання не можна рухати мишу над вікном.
Колір акценту береться з настройок Windows.

## Вимоги Microsoft, за якими це зроблено

- [Знімки екрана й зображення](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/screenshots-and-images)
- [Тексти сторінки](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/add-and-edit-store-listing-info)
- [Вимоги до пакунка](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/app-package-requirements)
- [Значки програми](https://learn.microsoft.com/en-us/windows/apps/design/iconography/app-icon-construction)
- [Імпорт сторінок одним файлом](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/import-and-export-store-listings)
