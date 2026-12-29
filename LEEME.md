# VUD09 1.0 | Código fuente para PS Vita

El archivo NOTAS.md describe la instalación y las limitaciones de Gofile e Internet Archive. Los scripts y archivos que intervienen en la compilación se conservan sin cambios.

## Compilar desde una copia limpia

Usa Linux con Git, Docker y acceso a los repositorios de las dependencias. Extrae este ZIP en un directorio nuevo y ejecuta desde su raíz los siguientes comandos. El script de compilación reemplaza bibliotecas del SDK, por lo que debe ejecutarse en un contenedor desechable.

```sh
sha256sum -c SHA256SUMS
bash fetch-sources.sh
docker run --rm -v "$PWD:/work" -w /work --entrypoint /bin/bash vitasdk/vitasdk@sha256:c09e4feba9e481f5c51ed6b1f1de4e6596c183a187aebc65ba3779102cc4290f tools/tls/build-openssl35.sh
```

El resultado esperado es `build-paf/VUD09-1.0.vpk`. El script aplica las adaptaciones para Vita, compila las bibliotecas y comprueba la versión, la identidad de LiveArea y la presencia de OpenSSL 3.5.10 en el ejecutable.

## Dependencias y créditos

`fetch-sources.sh` descarga las revisiones fijadas de OpenSSL, curl, libarchive y FileManager. El resto de bibliotecas del SDK procede de la imagen indicada arriba o del gestor de paquetes de VitaSDK. La compilación requiere conexión a Internet.

Consulta `licenses/`, `docs/THIRD_PARTY.md` y los avisos en `experimental/scepaf/`. Los componentes GPLv3 conservan sus condiciones. Esta distribución incluye el parche para OpenSSL 3.5.10 en `tools/tls/`.
