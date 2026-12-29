# esta app se realizo con IA asi que no leo lloros ñiñiñi

## VUD09 1.0 para PS Vita

[**Descargar VUD09-1.0.vpk**](https://github.com/Psdroid09/VUD09/releases/download/v1.0/VUD09-1.0.vpk) · [Ver lanzamiento](https://github.com/Psdroid09/VUD09/releases/tag/v1.0) · [Compilar desde el código fuente](LEEME.md)

VUD09 permite descargar archivos en la consola desde Google Drive, MediaFire, GitHub y Gofile. Puedes introducir un enlace, escanear un código QR o abrir un favorito.

## Limitaciones conocidas

- **Gofile admite un solo archivo por enlace.** Para compartir varios archivos, comprímelos juntos en un ZIP antes de subirlo a Gofile. Descarga el ZIP con VUD09 y extráelo en la Vita. Un enlace a una carpeta con varios archivos sueltos no permite descargarlos todos de una vez.
- **Internet Archive no funciona en la versión 1.0.** La opción sigue visible en la aplicación. Su corrección queda pendiente para la v2.

## Funciones

- Pausa, reanudación y cancelación de descargas.
- Navegación por carpetas compatibles y perfiles de GitHub.
- Extracción de archivos comprimidos desde la consola.
- Conexiones HTTPS con OpenSSL 3.5.10 integrado.

## Instalación y actualización manual

1. Descarga `VUD09-1.0.vpk`. El ZIP de fuentes es para quienes quieran compilar la aplicación.
2. Copia el VPK a `ux0:/` por USB o FTP. Si usas USB, termina la conexión antes de continuar.
3. Abre VitaShell, selecciona el VPK, pulsa **X** y confirma la instalación. Abre **VUD09** desde LiveArea.

Si ya tienes una edición con el identificador `PSDNP0001`, esta instalación la reemplaza. Termina las descargas y haz una copia de tus datos antes de actualizar. Para esta versión usa la actualización manual.

## Archivos

- `VUD09-1.0.vpk` — aplicación para PS Vita.
- `VUD09-1.0-fuentes.zip` — código, instrucciones de compilación, parches y licencias.
- `SHA256SUMS.txt` — sumas de verificación del VPK, las fuentes y estas notas.

Proyecto independiente de PsDroid09. Las marcas de los servicios pertenecen a sus respectivos titulares.

Consulta los [créditos y marcas](docs/THIRD_PARTY.md) y las [licencias de terceros](licenses/).
