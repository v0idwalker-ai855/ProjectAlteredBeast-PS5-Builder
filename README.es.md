# ProjectAlteredBeast-PS5-Builder

Crea **Altered Beast** (el juego de PlayStation 2 de 2005) como título homebrew nativo de PS5 a partir de **tu propia imagen del disco de PS2**.

*[Read in English](README.md)*

> **Estado: inicial.** Probado en una PS5 con firmware **14.23**, donde el juego arranca y se juega. No se ha probado en otros firmwares.
> La versión 0.2.3 se ha jugado en esa consola. Cuéntanos cómo funciona en la tuya y adjunta tu registro.
>
> **Novedades de la 0.2.4**
> - La imagen y la música de la pantalla de inicio de la PS5 salen de tu propio disco: el builder las saca de él en tu PC
> - Una pequeña red neuronal incluida en el builder redibuja la imagen para 4K ([Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)). No se envía nada a internet
>
> **Novedades de la 0.2.3**
> - La generación de fotogramas es ahora la de [PS5SX2](https://github.com/Swordpdf/PS5SX2) (flujo óptico de FSR 3): menos fallos gráficos que antes
> - Las barras, los textos y los iconos quedan fuera, y las imágenes creadas son tan nítidas como las del juego
> - Las esperas del controlador gráfico ya no ocupan el procesador, también gracias a PS5SX2
> - Las imágenes llegan a la pantalla a un ritmo más parejo
> - «Mostrar esta pantalla al inicio» está en la primera pestaña de los ajustes
>
> Las cosas pequeñas que se mueven rápido (burbujas, un pie) aún pueden verse borrosas un instante con la generación de fotogramas. Apágala para ver solo las imágenes del juego.
>
> Problema conocido: un enemigo puede aparecer sin cabeza.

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
| Portada | Muestra la imagen y toca la música que la PS5 tendrá en su pantalla de inicio, sacadas de tu disco. No hay nada que elegir |
| Gráficos, Controles, Cámara, General | Los ajustes con los que empieza el juego. Luego puedes cambiarlos en la consola |
| Crear | Pulsa **Crear carpeta para PS5**. El programa de tu disco se traduce y compila en tu PC: tarda varios minutos |

La imagen y la música se crean en tu PC y solo van a tu carpeta. No están incluidas aquí y no deben subirse a este repositorio.

### 3. Cópialo a la PS5

1. Abre un servidor FTP en la consola y conéctate desde el PC, por ejemplo con FileZilla.
2. Copia la carpeta **PPSA91988** completa a **/data/homebrew/**.
3. Móntala con ShadowMountPlus. El juego aparece en la pantalla de inicio.

### 4. Juega

Primero se abre la pantalla de ajustes; ciérrala para empezar. Durante la partida, mantén **L3 + R3** para abrirla de nuevo (se puede cambiar).

### Actualizar un juego que ya tienes

Crea la carpeta otra vez y reemplaza solo `eboot.bin`, `sce_sys` y `gamedata`, sin `gamedata/disc.iso`, que no cambió. Conserva **userdata**:
ahí están tus partidas y ajustes.

### Imagen y velocidad

| Ajuste | Qué hace |
| --- | --- |
| Calidad | **Equilibrada** (4x, la inicial), Rendimiento (3x), Calidad (6x, cerca de 4K) o Ultra (8x). Si va lento, baja un nivel |
| Reescalado | FSR 1 lleva la imagen a los 3840x2160 de la PS5. También se puede usar CAS o ninguno |
| Suavizar menús y textos | Redibuja las letras, los iconos y las barras del juego siguiendo sus bordes, y da nitidez a las texturas vistas de cerca. Parte de las texturas originales: no reemplaza ninguna |
| Relación de aspecto | 4:3, 16:9, 16:10, 21:9 o 32:9. Las anchas **muestran más escena**, no la estiran. Las barras y los menús del juego sí se ensanchan |
| Llenar la pantalla | Para monitores ultrawide que estiran la señal 16:9 de la PS5: así la vista ancha queda con su forma correcta |
| Generación de fotogramas | El juego dibuja 30 imágenes por segundo, como en PS2. Esto crea en la GPU una imagen entre cada dos, para llegar a 60 distintas por segundo; en 120 cada una se muestra dos veces. Añade un poco de retraso (unos 25 a 33 ms). Las barras y los textos quedan fuera, así que no se mueven |
| Salida a 120 Hz | Se usa si la pantalla la acepta; si no, 60 Hz. Se aplica al volver a abrir el juego |

Lo que cambias en la consola se guarda en `userdata/player.ini`, y copiar la carpeta otra vez no lo toca. Si después cambias un ajuste en el
builder, ese reemplaza al de la consola.

## Problemas

| Qué pasa | Qué probar |
| --- | --- |
| El builder no acepta el disco | Por ahora solo funciona la edición europea, SLES-53024 |
| La creación se detiene | Revisa el espacio libre y que extrajiste el ZIP completo. Mira `%LOCALAPPDATA%\ProjectAlteredBeast-PS5-Builder\last-build.log` |
| El builder se cierra con un aviso | Repórtalo con una captura del aviso |
| El juego se cierra en la PS5 | Una notificación muestra las últimas líneas del registro. Repórtalo con `logs/game.log` y `logs/startup.log` |
| No suena la música en la pantalla de inicio | Revisa la opción de música de la pantalla de inicio en Ajustes > Sonido > Salida de audio y vuelve a montar el juego. Los archivos creados antes de la 0.2.1 pueden no sonar en la consola: crea la carpeta otra vez y reemplaza `sce_sys/snd0.at9` |
| Sigue la carátula o la música anterior | Vuelve a montar el juego con ShadowMountPlus |

Abre un **issue** para reportar un problema e indica el firmware de tu consola. Nunca adjuntes la imagen del disco, `eboot.bin` ni otros
archivos del juego.

## Créditos

**Este proyecto sigue el camino de [TheSimpsonsGame-PS5-Builder](https://github.com/LoZazaMastro/TheSimpsonsGame-PS5-Builder), de LoZazaMastro.**
De ahí vienen la idea del builder para PC, el arranque nativo, el enlazado y el empaquetado. ¡Gracias! La lista completa está en
[CREDITS.md](CREDITS.md). Licencia: [GPL-3.0-or-later](LICENSE), sin garantía.
