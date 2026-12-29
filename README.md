# esta app se realizo con IA asi que no leo lloros ñiñiñi

## VUD09 1.0 para PS Vita

[**Descargar VUD09-1.0.vpk**](https://github.com/Psdroid09/VUD09/releases/download/v1.0/VUD09-1.0.vpk) · [Ver lanzamiento](https://github.com/Psdroid09/VUD09/releases/tag/v1.0) · [Compilar desde el código fuente](LEEME.md)

VUD09 permite descargar archivos en la consola desde Google Drive, MediaFire, GitHub y Gofile. Puedes introducir un enlace, escanear un código QR o abrir un favorito.

**Creada por [PsDroid09](https://github.com/Psdroid09).**

> **No necesitas instalar ningún plugin de Internet adicional.** VUD09 incluye OpenSSL 3.5.10 para las conexiones HTTPS.

## Limitaciones conocidas

- **Gofile admite un solo archivo por enlace.** Para compartir varios archivos, comprímelos juntos en un ZIP antes de subirlo a Gofile. Descarga el ZIP con VUD09 y extráelo en la Vita. Un enlace a una carpeta con varios archivos sueltos no permite descargarlos todos de una vez.
- **Internet Archive no funciona en la versión 1.0.** La opción sigue visible en la aplicación. Su corrección queda pendiente para la v2.

## Funciones

- Pausa, reanudación y cancelación de descargas.
- Navegación por carpetas compatibles y perfiles de GitHub.
- Extracción de archivos comprimidos desde la consola.
- Conexiones HTTPS con OpenSSL 3.5.10 integrado.

## Cómo instalar VUD09

Necesitas una PS Vita preparada para ejecutar aplicaciones caseras (homebrew), VitaShell y una conexión Wi-Fi para descargar archivos.

1. [Descarga **VUD09-1.0.vpk**](https://github.com/Psdroid09/VUD09/releases/download/v1.0/VUD09-1.0.vpk) en tu PC o celular.
2. Abre **VitaShell** en la consola y conecta la Vita por USB o FTP. Copia el archivo VPK a `ux0:/`.
3. Si usaste USB, expulsa la unidad desde el PC y sal del modo USB en VitaShell.
4. En VitaShell, abre `ux0:/`, selecciona `VUD09-1.0.vpk`, pulsa **X** y confirma la instalación.
5. Vuelve a **LiveArea**, abre la burbuja de **VUD09** y pulsa **Iniciar**.

**Si ya tienes una versión anterior**, termina las descargas y haz una copia de tus datos antes de instalar el VPK. La instalación reemplaza la edición con el identificador `PSDNP0001`. Las actualizaciones de esta versión se instalan manualmente.

## Cómo usar VUD09

### Descargar un archivo

1. Conecta la Vita a Wi-Fi y abre **Descargas**.
2. Selecciona el campo **URL**, pulsa **X** y escribe el enlace público del archivo. También puedes usar el botón **QR** para escanear el enlace con la cámara.
3. Comprueba que el enlace aparezca en **URL**. Selecciona **▶** y pulsa **X** para iniciar la descarga.
4. Para hacer una pausa, selecciona **Ⅱ**. Pulsa **▶** cuando quieras reanudar la descarga.
5. Abre **Archivos** para localizar el archivo descargado. Si descargaste un ZIP, selecciónalo y elige dónde extraer su contenido.

### Enviar un enlace desde el celular

Conecta el celular y la Vita a la misma red Wi-Fi. En **Descargas**, abre **QR** y elige **Recibir enlace desde el celular**. Sigue las instrucciones en pantalla. Cuando aparezca la URL en la Vita, pulsa **▶** para descargar.

### Organizar las descargas

- **Cola** te permite consultar las descargas pendientes.
- **Favoritos** guarda los enlaces que quieras volver a usar.
- **Ajustes** reúne las opciones de la aplicación.

## Archivos

- `VUD09-1.0.vpk` — aplicación para PS Vita.
- `VUD09-1.0-fuentes.zip` — código, instrucciones de compilación, parches y licencias.
- `SHA256SUMS.txt` — sumas de verificación del VPK, las fuentes y estas notas.

## Créditos

**Autor y creador de VUD09 — [PsDroid09](https://github.com/Psdroid09).**

VUD09 es un proyecto independiente. Las marcas de los servicios pertenecen a sus respectivos titulares.

Consulta los [créditos y marcas](docs/THIRD_PARTY.md) y las [licencias de terceros](licenses/).
