# summit-vintage

> **Se mudó a [tomasruffo/summit-vintage-mod](https://github.com/tomasruffo/summit-vintage-mod).** Esta copia queda como historial; las novedades van allá.

Un parche para el firmware del Novation Summit, pensado para usarse junto al
mod [gipfel_mpe](https://github.com/michaelkollmann/gipfel_mpe). Hace que los
controles **Diverge** y **Drift** de cada sonido manejen un modelo de cómo
se desafinan los osciladores analógicos (clase Prophet-5 / OB-Xa), basado en
hojas de datos y en otras emulaciones, en vez de la tabla fija y la deriva
compartida del firmware original:

- **Drift independiente por voz (#1):** cada voz y cada oscilador se mueven
  por su cuenta, por temperatura y por una deriva lenta propia.
- **Escala por octava (#2):** un ajuste para emparejar el batido en todo el
  teclado (por defecto apagado).
- **Voces únicas y error por octava (#5):** las 16 voces tienen su propio
  carácter, y el error crece al alejarse de C4, como en un oscilador real.
- **Filter Diverge realista (#7):** el filtro de cada voz se corre al azar,
  como en un equipo real, en vez de alternar brillante/oscuro voz por voz.
  Son 16 bytes del firmware; con FltDiverge en 0, igual al original.
- **Volumen y envolventes por voz (#3, #4):** con Diverge arriba, cada voz
  suena apenas más suave que otras (hasta 0,8 dB a Diverge 32, según OB-Xf)
  y sus envolventes de modulación llegan un poco menos lejos (hasta 2 %),
  siempre lo mismo para cada voz. Los tiempos de las envolventes no se
  pueden variar por voz en el Summit.

Con Diverge y Drift en 0, un sonido queda exactamente como en el original.

**Estado:** armado y verificado contra el firmware oficial 2.2. Pasa 47 tests
en la PC, 24 en el simulador del Summit de gipfel_mpe, y los tests del propio
MPE contra MPE + vintage (156 pasan; las 3 diferencias son la etiqueta de
versión). Dos revisiones independientes no encontraron nada que pueda colgar
el equipo; todos sus hallazgos ya están arreglados. El volumen y las
envolventes por voz son posteriores a esas revisiones. No pierde ningún ciclo de modulación a la
velocidad de procesador calibrada como la del Summit real. **Nunca** se
instaló en un equipo. Cómo instalarlo vos, y cómo volver al original:
[docs/instalar.md](docs/instalar.md).

El modelo, los números con sus fuentes, cómo se aplica, las mediciones y la
base para las mejoras siguientes están en [docs/modelo.md](docs/modelo.md).

## Archivos

| Archivo | Qué es |
|---|---|
| `patches/vintage/vintage.h` | Interfaz y estructuras del modelo |
| `patches/vintage/vintage_model.c` | El modelo: carácter, deriva y desvío. No toca el firmware |
| `patches/vintage/vintage_hooks.c` | La tarea de cada milisegundo: escribe el modelo en la tabla de Diverge del firmware |
| `patches/vintage/vintage_inner_stock.c` | El enganche para el parche solo (llama a `mod_update`) |
| `patches/vintage/vintage_inner_mpe.c` | El enganche junto al MPE (llama a `mpe_mod_update`) |
| `patches/vintage/patch.py` | Definición del parche solo (etiqueta `VNT1`) |
| `patches/vintage/with_mpe.py` | Definición MPE + vintage (etiqueta `MPV1`) |
| `tests/host/` | Tests en la PC y chequeo de compilación para el Summit |
| `tests/sim/test_vintage.py` | Tests en el simulador de gipfel_mpe |
| `tests/sim/vintage_as_mpe.py` | Plugin para correr los tests del MPE contra MPE + vintage |
| `tools/flt_diverge_table.py` | Genera y verifica los factores del Filter Diverge |

## Cómo probarlo

Tests en la PC (necesita `gcc`):

```bash
tests/host/run.sh
```

Además, compilar para el Summit con los flags del proyecto (necesita
`arm-none-eabi-gcc` y una copia de gipfel_mpe):

```bash
GIPFEL=/ruta/a/gipfel_mpe tests/host/run.sh
```

En el simulador: copiar `patches/vintage` a `gipfel_mpe/patches/vintage` y
`tests/sim/*.py` a `gipfel_mpe/tests/`, bajar el firmware oficial con
`scripts/fetch-firmware.sh` y, desde la carpeta de gipfel_mpe:

```bash
python3 -m pytest tests/test_vintage.py
```

```bash
PYTHONPATH=tests:. python3 -m pytest -p vintage_as_mpe tests/test_mpe_*.py
```
