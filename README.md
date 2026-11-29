<p align="center"><img src="skin/icon.png" width="64" alt="Black2"></p>

<h1 align="center">Neko Desktop</h1>

<p align="center">Пиксельный кот для рабочего стола</p>

<p align="center"><img alt="Windows x64" src="https://img.shields.io/badge/Windows-x64-0078D4"> <img alt="Linux X11" src="https://img.shields.io/badge/Linux-X11%20preview-333333"></p>

<p align="center"><a href="https://github.com/Aracei/Neko-Desktop/releases/latest">Скачать релиз</a> · <a href="https://github.com/Aracei/Black-Kitty-OBS">Black Kitty для OBS</a> · <a href="https://t.me/cat_headphone">Telegram</a></p>

## Запуск

**Windows 10/11 x64.** Распакуй ZIP и запусти **Neko Desktop.exe**. Black2 встроен в файл. Для управления дважды щёлкни по значку в трее. Автозапуск включается в настройках галочкой «Запускать вместе с Windows».

Кот пропускает клики, умеет следовать за курсором и засыпать. Если выключить следование, ЛКМ отправляет его к случайной точке на мониторе, где сделан щелчок. Размер, прозрачность и темп движения меняются в настройках.

## Старые скины Aneko

1. Скачай нужный скин из [Aneko-skin](https://github.com/pass-with-high-score/Aneko-skin/tree/main/skins).
2. Распакуй его и нажми **«Папка скина…»**. Выбери папку с файлами PNG.
3. Кнопка **«Вернуть Black2»** возвращает встроенного кота.

Поддерживаются классические PNG-наборы и пакеты вроде Boris с именами кадров из skin.xml. Для ожидания, сна и восьми направлений используются до двух кадров на состояние. Полные сценарии анимации и параметры движения из XML не импортируются. Каталог сторонних скинов скачивается отдельно. Black2 указан в каталоге как работа tajas20006.

## Linux · предварительная версия

Нужны сеанс **X11** с композитингом, Python 3, библиотеки X11/XFixes и PySide6. На Wayland запуск отключён. Вариант Linux поставляется в исходном виде.

    python3 -m venv .venv
    .venv/bin/pip install -r requirements-linux.txt
    QT_QPA_PLATFORM=xcb .venv/bin/python neko-linux.py

Настройки открываются при запуске и через системный трей, если он доступен. Для автозапуска из менеджера сеанса добавь эту же команду с абсолютными путями и аргументом --autostart.

## Сборка Windows

Установи [w64devkit](https://github.com/skeeto/w64devkit/releases) и передай путь к его папке bin.

    pwsh -File build-windows.ps1 -Toolchain C:/tools/w64devkit/bin

Используются Win32 и GDI+. Кадры кэшируются для выбранного размера. При простое обновления происходят реже, а неподвижный кадр повторно не рисуется.

## Канал автора

[Котовасия · @cat_headphone](https://t.me/cat_headphone) — Telegram-канал Aracei.

