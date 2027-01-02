<p align="center">
  <img src="res/zenith.svg" width="92" alt="Cumbre y sol naranja">
</p>

<h1 align="center">ZenithView</h1>

<p align="center">
  Fotos, vídeos y música en una sola aplicación para Windows 10 y 11.<br>
  Es de código abierto y puedes probarla sin instalarla.
</p>

<p align="center">
  <strong><a href="https://github.com/K320X/ZenithView/releases/download/zenith-v1.1.1/ZenithView-1.1.1-Windows-x64.zip">Descargar ZenithView 1.1.1 para Windows x64</a></strong><br>
  <a href="https://github.com/K320X/ZenithView/releases">Versiones</a> ·
  <a href="#zenith-backup-para-iphone">Zenith Backup</a> ·
  <a href="#modo-compacto">Modo compacto</a> ·
  <a href="docs/guia.md">Guía de uso</a> ·
  <a href="docs/guia.md#atajos">Atajos</a> ·
  <a href="docs/desarrollo.md">Desarrollo</a> ·
  <a href="#licencia">GPL-3.0-or-later</a>
</p>

![ZenithView con una foto de los Alpes al atardecer, la barra de herramientas y siete miniaturas](docs/fotos.png)

## Fotos y vídeos en la misma galería

Abre una foto y pulsa **Av Pág** para pasar al archivo siguiente, aunque sea un vídeo.
Con **Re Pág** vuelves atrás. Pulsa **B** para mostrar u ocultar las miniaturas
y **I** para consultar los datos de la cámara o del vídeo.

¿Tienes las fotos del móvil repartidas entre muchas carpetas? En **Más → Ver fotos de subcarpetas…**
elige la carpeta que las contiene. ZenithView las reúne en una sola galería y deja cada archivo en su sitio.
[Cómo abrir las fotos de un teléfono](docs/guia.md#ver-fotos-de-subcarpetas).

Para imprimir, pulsa **Ctrl+P** o haz clic derecho en la foto y elige **Imprimir**.
Comprueba el encuadre en la vista previa y elige impresora, papel, orientación y copias.

## Zenith Backup para iPhone

Abre **Zenith Backup.exe** por separado o elige **Más → Abrir Zenith Backup**.
Puedes seguir usando el visor mientras copias fotos y vídeos por USB. Cada iPhone tiene
su propio perfil, destino e historial. Si quieres que la copia empiece al conectar el teléfono,
activa la copia automática de ese perfil y el inicio de Backup con Windows.

![Resumen de un iPhone de ejemplo, con el destino de las copias y los archivos nuevos](docs/iphone.png)

Consulta [cómo guardar fotos, descargar música y eliminar archivos del iPhone](docs/guia.md#zenith-backup-para-iphone)
antes de borrar originales. El borrado por USB puede ser irreversible.

## Encuentra un momento del vídeo

Haz doble clic en otro vídeo para reproducirlo en la última ventana de vídeo que usaste.
Para ver los dos a la vez, mantén pulsada **Mayús** mientras abres el segundo.

Pasa el ratón por la barra para ver el fotograma y su tiempo sin interrumpir la reproducción.
Si arrastras, el vídeo se pausa hasta que sueltes el ratón. También puedes cambiar la velocidad,
elegir la pista de audio y cargar subtítulos.

![Una aurora vista desde la Estación Espacial Internacional. El vídeo está en 1:17 y la vista previa muestra 0:48](docs/video.png)

Con **L** y **R** puedes girar una foto o un vídeo 90° y con **H** puedes verlo en espejo.
**En los formatos compatibles, ZenithView guarda estos cambios en el original.**
Consulta [qué se guarda en cada formato y cómo exportar una copia](docs/guia.md#girar-y-voltear).

## Música

Al abrir una canción, ZenithView prepara una lista con la música de esa carpeta.
El vinilo muestra la carátula del álbum y gira a la velocidad de reproducción.
Puedes arrastrarlo en cualquier dirección para buscar un punto de la canción.

![Reproductor de música con la carátula en el vinilo, el título, el artista y los controles de reproducción](docs/musica.png)

### Modo compacto

Pulsa **Compactar** para dejar los controles en el borde superior de la pantalla,
encima de las demás ventanas. Arrastra desde el tiempo para mover el reproductor.
ZenithView recuerda dónde lo dejaste. Pulsa **Esc** para volver al tamaño completo.

<p align="center">
  <img src="docs/compacto.png" width="507" alt="Reproductor compacto con anterior, siguiente, pausa, volumen, tiempo y más opciones">
</p>

### Lista de reproducción

Pulsa **B** para ver la lista. Arrastra las canciones para cambiar el orden de reproducción
o elige entre el modo aleatorio, repetir la lista y repetir una sola pista.

![Lista de canciones con carátulas, artista, álbum, formato y duración. La canción actual se destaca en naranja](docs/lista.png)

## Primeros pasos

1. Extrae el ZIP completo en una carpeta donde puedas escribir y abre **ZenithView.exe**.
2. Arrastra un archivo a la ventana o pulsa **Ctrl+O** para empezar.
3. Si quieres tenerlo en Inicio y en «Abrir con», pulsa **Instalar ZenithView** en la [pantalla de bienvenida](docs/guia.md#primeros-pasos). Tú eliges las aplicaciones predeterminadas en Windows.

<p align="center">
  <img src="docs/inicio.png" width="640" alt="Bienvenida de ZenithView con Abrir archivo, Abrir Zenith Backup e Instalar ZenithView">
</p>

En **Más → Actualizaciones** puedes consultar la versión y elegir si quieres que se actualice al cerrar.
El ejecutable carece de certificado Authenticode. El actualizador comprueba la firma del manifiesto
y las huellas SHA-256 de los archivos. [Cómo funcionan las actualizaciones](docs/guia.md#actualizaciones-de-windows).

<a name="origen-y-licencia"></a>

## Licencia

ZenithView se distribuye bajo la **[GNU GPL versión 3 o posterior](LICENSE)**.
K320X mantiene y modifica la edición de Windows desde el 29 de diciembre de 2026.

[Créditos y licencias de terceros](THIRD_PARTY_NOTICES.md) · [Créditos de las capturas](docs/guia.md#créditos-de-las-capturas)
