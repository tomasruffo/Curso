# Instalar summit-vintage en tu Summit

Guía para Mac, donde gipfel_mpe está probado. **Vos corrés cada comando en
tu terminal**; ningún agente instala nada en el equipo. Corré los comandos de
a uno, en orden.

Necesitás: el Summit con el firmware oficial 2.2 (en Settings dice
**126.778**), un cable USB, Novation Components, git, Python 3 y Docker
(OrbStack o Docker Desktop, abierto).

## 1. Antes de empezar

1. **Backup de tus sonidos** con Novation Components. Cualquier
   actualización de firmware puede cambiar o borrar lo guardado.
2. **Probá la entrada de emergencia, con el firmware original todavía:**
   apagá el Summit, mantené apretados los **tres botones a la izquierda de la
   pantalla** y prendelo. Tiene que aparecer como **`Summit Bootloader`**
   (por ejemplo, en Components). Apagalo y prendelo normal.
3. **Opcional, para comparar después:** grabá un pad o un acorde largo con
   el original, con los valores que vas a usar (por ejemplo Diverge 32,
   Drift 16, FltDiverge 25).

## 2. Bajar el código

```bash
git clone https://github.com/michaelkollmann/gipfel_mpe.git
```

```bash
cd gipfel_mpe
```

```bash
git checkout 25e2f56cd3a4
```

```bash
git clone --branch claude/pensive-keller-l2p5c4 https://github.com/tomasruffo/Curso.git ../Curso
```

```bash
../Curso/summit-vintage/scripts/copy-into-gipfel.sh .
```

El último comando copia el parche y sus tests a gipfel_mpe. Si gipfel_mpe no
está en la versión que se probó, no copia nada.

## 3. Bajar el firmware oficial

```bash
scripts/fetch-firmware.sh --all
```

Lo baja de Novation y verifica que sea exactamente el archivo esperado.

## 4. Armar la imagen

**Solo vintage (recomendado para la primera prueba: menos cambios):**

```bash
scripts/build-image.sh patches/vintage/patch.py
```

**O vintage junto con el MPE:**

```bash
scripts/build-image.sh patches/vintage/with_mpe.py
```

Primero corre **todos** los tests del proyecto, incluidos los de vintage. La
primera vez arma también el entorno de Docker (unos 3 minutos). En total
puede tardar entre 10 y 20 minutos. Si algún test falla, no arma nada:
**pasame la salida y no sigas.**

Si todo pasa, al final imprime `== Ready to flash`, el archivo, su SHA-256,
los pasos de recuperación y **los comandos exactos para instalar**. El SHA-256
no tiene que coincidir con el de nadie más: depende del compilador.

## 5. Preparar la herramienta de instalación (una sola vez)

```bash
python3 -m venv .venv
```

```bash
.venv/bin/pip install -r requirements-hw.txt
```

## 6. Instalar

1. Conectá el Summit por USB y prendelo.
2. Copiá y corré, de a uno, los tres comandos que imprimió `build-image.sh`:
   - `flash.py check …`: revisa el archivo;
   - `flash.py flash … --dry-run`: ensayo contra un Summit simulado, no
     manda nada;
   - `flash.py flash … --log …`: la instalación real. Te pide que escribas
     **`flash`** para confirmar.
3. No desconectes ni apagues mientras instala. Al terminar, el Summit se
   reinicia solo y `flash.py` confirma la versión.

## 7. Comprobar

1. **Pantalla de arranque:** `VNT1 Ver 126.778` (solo vintage) o
   `MPV1 Ver 126.778` (con MPE). Así sabés que el parche está.
2. **Volumen bajo** la primera vez.
3. **Diverge 0 y Drift 0** (un sonido Init): tiene que sonar igual que
   siempre.
4. **Diverge 127, Drift 0**, acorde en notas agudas: desafinado fijo y
   notorio. Confirma que el parche funciona.
5. **Drift 127, Diverge 0**, acorde largo: cada nota se mueve por su cuenta,
   despacio (en varios segundos).
6. Después probá con los valores recomendados (pads: Diverge 32–48, Drift
   12–20, FltDiverge 20–30).
7. **Anotá la instalación** en `docs/hardware-log.md` de gipfel_mpe: fecha,
   commit, SHA-256 de la imagen y resultado.

Si algo suena raro (saltos de afinación, notas colgadas, ruidos, algo que
cambia solo), anotá qué estabas haciendo y volvé al original.

## Volver al firmware original

Con el Summit funcionando, o desde la entrada de emergencia:

```bash
.venv/bin/python -I tools/flash.py flash firmware/summit-firmware-2.2-build2121.syx
```

O con Novation Components, como una actualización normal.

**Si el Summit no arranca:** apagalo, mantené los tres botones a la izquierda
de la pantalla y prendelo. Aparece como `Summit Bootloader`; instalá el
original con el comando de arriba o con Components. El bootloader nunca se
modifica.

**Si la instalación se corta:** `flash.py` se detiene a los 10 segundos sin
respuesta. Entrá con los tres botones y empezá de nuevo desde el principio.

## Otros sistemas

Esta guía es para Mac. En Linux los pasos son los mismos. En Windows el
armado necesita WSL y la instalación cambia; gipfel_mpe no lo prueba ahí.
