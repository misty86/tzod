# Tank: Zone of Death — сетевая версия: заметки для агентов и людей

Порт игры Tank: Zone of Death 1.51.3 (2010) на VS 2022 / CMake с сетевой игрой по UDP
(ENet, lockstep: все компьютеры считают один и тот же мир, хост задаёт такт).
Основная ветка — `master`, код игры в `game/`. Игроки получают релизы с GitHub,
а установленная игра обновляется сама (`RELEASING.md`).

## Сборка (Windows)

Нужна Visual Studio 2022 (хватит Build Tools) с компонентом C++ (x86/x64) и CMake.

```
game\make\build.cmd                      # Release -> game\build\bin\tank.exe (версия "dev")
game\make\build.cmd build 1.52.1         # так собирает релиз GitHub Actions
```

Сборка с покадровыми контрольными суммами мира (сервер останавливается на первом
рассинхроне) для тестов: в «Developer Command Prompt for VS 2022» (x86):
```
cmake -S game -B game\build-netdbg -G Ninja -DCMAKE_BUILD_TYPE=Release -DTZOD_NETWORK_DEBUG=ON
cmake --build game\build-netdbg
```
Исходники подхватываются через GLOB: после добавления `.cpp` перезапустите `cmake -S ... -B ...`.

Игра запускается из папки `game` (там `data/`), или из пакета:
`powershell -ExecutionPolicy Bypass -File game\make\package.ps1` собирает `dist\tzod-net-dev\` и zip.

## Тесты

```
powershell -ExecutionPolicy Bypass -File game\tests\net-tests.ps1 -Build build-netdbg   # ~3 минуты
```
Хост, клиенты и боты на порту 1946, окна свёрнуты, звук выключен. Проверяются плохая сеть,
заморозка клиента, перетаскивание окна хоста, переподключение и эталонные записи
(`game/tests/replays/*.tzrec`). Перед коммитом изменений в логике игры или сети всё должно
быть PASS.

Эталонные записи ловят любое изменение поведения игры. Если геймплей поменялся намеренно
(баланс, оружие, физика, боты), перезапишите их на обеих сборках и закоммитьте новые файлы
вместо старых:
```
powershell -ExecutionPolicy Bypass -File game\tests\net-tests.ps1 -Build build-netdbg -Tests record-golden
powershell -ExecutionPolicy Bypass -File game\tests\net-tests.ps1 -Build build -Tests record-golden
git rm game/tests/replays/<старые>.tzrec
```
GitHub Actions проверяет эталоны release-сборки на каждом push и перед релизом.

## Правила, которые легко нарушить

- **Детерминизм.** Логика мира должна давать одинаковый результат на всех компьютерах:
  случайность в логике только `net_rand`/`net_frand`, для эффектов `rand`/`frand`. Логика
  не читает локальное состояние: время, размер окна, настройки игрока, порядок обхода
  `std::map` по указателям. Всё, что меняет мир, идёт через поток кадров от хоста.
- **Кодировки.** Исходники в UTF-8, строки в exe в cp1251 (шрифт игры). `game/data/lang.cfg`
  и `game/balance.cfg` в cp1251 с CRLF: правьте так, чтобы кодировка сохранилась.
- **Баланс** (`game/balance.cfg`, окно F9) хранится в git и попадает в релиз. Игра
  переписывает этот файл при выходе (например `1.70` → `1.7`): такие случайные изменения
  не коммитьте.
- **Не коммитить**: `config.cfg`, `log.txt`, `*.log`, `network_dump_*.txt`, папки сборки,
  архивы релизов (`*.zip`, `dist/`).
- Новые файлы, нужные игре вне `game/data`, добавьте в `game/make/package.ps1`, иначе их
  не будет в релизе.

## Список изменений

Каждое изменение, которое заметят игроки, допишите строкой в раздел `## Не выпущено`
в `CHANGELOG.md` в том же коммите. Пишите по-русски, для игроков, а не про код. Из этих
строк получаются описание релиза и окно «Доступна новая версия» в игре.

## Релиз

По `RELEASING.md`: раздел версии в `CHANGELOG.md`, затем тег `v<версия>` и push.
Остальное делает GitHub Actions.

## Как устроено обновление

`src/tank/Updater.cpp`: при первом показе главного меню игра запрашивает
`api.github.com/repos/misty86/tzod/releases` и сравнивает теги со своей версией
`TZOD_VERSION` (у сборки `dev` проверки нет). По кнопке «Обновить» запускается
`update.ps1` из папки игры. Он ждёт выхода игры, скачивает zip релиза, копирует его поверх
папки и запускает игру. `config.cfg`, сохранения и свои карты остаются.
