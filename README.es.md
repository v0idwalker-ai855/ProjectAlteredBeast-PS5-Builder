# ProjectAlteredBeast-PS5-Builder

Crea **Altered Beast** (el juego de PlayStation 2 de 2005) como título homebrew nativo de PS5 a partir de **tu propia imagen del disco de PS2**.

*[Read in English](README.md)*

> **Estado: inicial.** El builder y el título compilan y pasan las comprobaciones. Las pruebas en consola acaban de empezar: puede haber
> fallos. Si encuentras uno, repórtalo con tu registro.

## ¿Qué es esto?

*Altered Beast* (en Japón, *Juuouki: Project Altered Beast*) salió para PlayStation 2 en 2005 y nunca llegó a consolas más nuevas. Este proyecto
te permite jugar **tu propia copia** en una PS5 con homebrew.

- **Es un programa de Windows, no el juego.** Le das la imagen de tu disco y él crea en tu PC un título para PS5.
- **No es un emulador corriente.** El código de PS2 del juego se traduce a C++ y se compila para el procesador de la PS5. El renderizador de PCSX2
  dibuja la imagen con Vulkan, hasta a 8 veces la resolución original.
- **No es una descarga del juego.** Sin tu propio disco no hay nada que jugar.

## Sin archivos del juego y sin afiliación

Proyecto de fans no oficial y sin fines comerciales. **No está afiliado, respaldado ni relacionado con SEGA, Sony ni ningún otro titular de
derechos.** Los nombres y marcas son de sus dueños y solo se usan para indicar con qué juego funciona.

- Solo compartimos código. **No se incluye código del juego, gráficos, sonido, imagen de disco, BIOS ni claves.**
- **Necesitas tu propia copia del juego.** El builder lee tu imagen en tu PC y no la modifica. No la pidas aquí.
- La carpeta creada contiene tu copia del juego y es para tu uso: **no la compartas**, ni tampoco su `eboot.bin`.

Lee [LEGAL.md](LEGAL.md#español) antes de usar o compartir este proyecto. Ahí también está cómo contactarnos si eres titular de derechos.

## Qué necesitas

- Windows 10 u 11 de 64 bits, con unos 6 GB libres. Mejor con 8 GB de memoria o más.
- Tu propio **Altered Beast de PS2, edición europea (SLES-53024)**, en `.iso`. Otras ediciones todavía no funcionan.
- Una PS5 con homebrew que admita títulos nativos, con [ShadowMountPlus](https://github.com/drakmor/shadowMountPlus).

## Paso a paso

### 1. Prepara el builder

1. Abre **[Releases](https://github.com/v0idwalker-ai855/ProjectAlteredBeast-PS5-Builder/releases)** y descarga el ZIP **ProjectAlteredBeast-PS5-Builder**, no los archivos «Source code». Extráelo **completo** y
   deja la carpeta `toolchain` junto al programa.
2. Vuelca tu propio disco a un archivo `.iso`.
3. Abre **ProjectAlteredBeast-PS5-Builder.exe**. Usa el idioma de tu sistema; se cambia abajo a la izquierda.

### 2. Recorre las páginas

| Página | Qué hacer |
| --- | --- |
| Archivos | Suelta tu `.iso` en la ventana y elige la carpeta de destino |
| Portada | Opcional: una imagen y música tuyas para la pantalla de inicio de la PS5 |
| Gráficos, Controles, Cámara, General | Los ajustes con los que empieza el juego. Luego puedes cambiarlos en la consola |
| Crear | Pulsa **Crear carpeta para PS5**. El programa de tu disco se traduce y compila en tu PC: tarda varios minutos |

Si hay un `cover.jpg` o `.png` y un `music.mp3` o `.wav` junto al programa o al `.iso`, se usan solos. En la PS5, una canción de más de 85
segundos se corta ahí. La carátula y la música del juego no están incluidas; las tuyas no deben subirse aquí.

### 3. Cópialo a la PS5

1. Abre un servidor FTP en la consola y conéctate desde el PC, por ejemplo con FileZilla.
2. Copia la carpeta **PPSA91988** completa a **/data/homebrew/**.
3. Móntala con ShadowMountPlus. El juego aparece en la pantalla de inicio.

### 4. Juega

Primero se abre la pantalla de ajustes; ciérrala para empezar. Durante la partida, mantén **L3 + R3** para abrirla de nuevo (se puede cambiar).

### Actualizar un juego que ya tienes

Crea la carpeta otra vez y reemplaza solo `eboot.bin`, `sce_sys` y `gamedata`, sin `gamedata/disc.iso`, que no cambió. Conserva **userdata**:
ahí están tus partidas y ajustes.

## Problemas

| Qué pasa | Qué probar |
| --- | --- |
| El builder no acepta el disco | Por ahora solo funciona la edición europea, SLES-53024 |
| La creación se detiene | Revisa el espacio libre y que extrajiste el ZIP completo. Mira `%LOCALAPPDATA%\ProjectAlteredBeast-PS5-Builder\last-build.log` |
| El builder se cierra con un aviso | Repórtalo con una captura del aviso |
| El juego se cierra en la PS5 | Una notificación muestra las últimas líneas del registro. Repórtalo con `logs/game.log` y `logs/startup.log` |
| Sigue la carátula o la música anterior | Vuelve a montar el juego con ShadowMountPlus |

Abre un **issue** para reportar un problema e indica el firmware de tu consola. Nunca adjuntes la imagen del disco, `eboot.bin` ni otros
archivos del juego.

## Créditos

**Este proyecto sigue el camino de [TheSimpsonsGame-PS5-Builder](https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder), de LoZazaMastro.**
De ahí vienen la idea del builder para PC, el arranque nativo, el enlazado y el empaquetado. ¡Gracias! La lista completa está en
[CREDITS.md](CREDITS.md). Licencia: [GPL-3.0-or-later](LICENSE), sin garantía.
