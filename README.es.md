# ProjectAlteredBeast-PS5-Builder

Crea **Altered Beast** (el juego de PlayStation 2 de 2005) como título homebrew nativo de PS5 a partir de **tu propia imagen del disco de PS2**.

*[Read in English](README.md)*

> **Estado: inicial.** El builder y el título compilan y pasan las comprobaciones. Las pruebas en consola acaban de empezar: puede haber
> fallos. Si encuentras uno, repórtalo con tu registro.

## Sin archivos del juego y sin afiliación

Proyecto de fans no oficial y sin fines comerciales. **No está afiliado, respaldado ni relacionado con SEGA, Sony ni ningún otro titular de
derechos.** Los nombres y marcas son de sus dueños y solo se usan para indicar con qué juego funciona.

- Solo compartimos código. **No se incluye código del juego, gráficos, sonido, imagen de disco, BIOS ni claves.**
- **Necesitas tu propia copia del juego.** El builder lee tu imagen en tu PC y no la modifica. No la pidas aquí.
- La carpeta creada contiene tu copia del juego y es para tu uso: **no la compartas**, ni tampoco su `eboot.bin`.
- Las normas sobre copias de seguridad y homebrew cambian según el país. Eres responsable de cumplir las del tuyo.

## Qué necesitas

- Windows 10 u 11 de 64 bits, con unos 6 GB libres. Mejor con 8 GB de memoria o más.
- Tu propio **Altered Beast de PS2, edición europea (SLES-53024)**, en `.iso`. Otras ediciones todavía no funcionan.
- Una PS5 con homebrew que admita títulos nativos, con [ShadowMountPlus](https://github.com/drakmor/shadowMountPlus).

## Cómo se instala

1. Descarga el ZIP de **Releases** y extráelo **completo**. La carpeta `toolchain` debe quedar junto al programa.
2. Abre **ProjectAlteredBeast-PS5-Builder.exe**.
3. **Archivos:** suelta tu `.iso` en la ventana y elige la carpeta de destino.
4. **Portada:** el arte propio del proyecto o una imagen tuya y, si quieres, tu música. Suena en el builder y en la pantalla de inicio de la
   PS5 al seleccionar el juego. Si hay un `cover.jpg` o `.png` y un `music.mp3` o `.wav` junto al programa o al `.iso`, se usan solos.
   En la PS5, una canción de más de 85 segundos se corta ahí.
   La carátula y la música del juego no están incluidas; las tuyas se convierten en tu PC y no deben subirse aquí.
5. **Gráficos, Controles, Cámara, General:** el builder pasa por todos los ajustes. Pulsa **Siguiente** en cada página.
6. **Crear:** pulsa **Crear carpeta para PS5**. Tarda varios minutos.
7. Copia la carpeta **PPSA91988** a **/data/homebrew/** en la PS5, por ejemplo con un programa FTP.
8. Móntala con ShadowMountPlus. El juego aparece en la pantalla de inicio.

Antes de empezar se abre la pantalla de ajustes. Durante la partida se abre manteniendo **L3 + R3**, combinación que puedes cambiar.

## Créditos

**Este proyecto sigue el camino de [TheSimpsonsGame-PS5-Builder](https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder), de LoZazaMastro.**
De ahí vienen la idea del builder para PC, el arranque nativo, el enlazado y el empaquetado. ¡Gracias! La lista completa está en
[CREDITS.md](CREDITS.md). Licencia: [GPL-3.0-or-later](LICENSE), sin garantía.
