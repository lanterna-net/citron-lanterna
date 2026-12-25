# Citron Lanterna: jugar online en el servidor de pruebas de Lanterna

Esta es una copia modificada de [Citron Neo](https://github.com/citron-neo/emulator) (GPL),
preparada para conectarse al **servidor de pruebas de Lanterna** (en Azure). Con ella ya se probó
online contra Switch reales:

- **Super Smash Bros. Ultimate**: arenas.
- **Mario Kart 8 Deluxe**: carreras.

## Qué necesitas

- Windows 10/11 de 64 bits y una tarjeta gráfica con Vulkan.
- **Las claves (`prod.keys`), el firmware y los juegos sacados de TU PROPIA Switch.** Aquí no se
  reparte nada de eso ni se va a dar.
- Que el juego esté en la misma versión que la consola de Sagaz: SSBU 13.0.5 y MK8D 4.0.1 (con su
  DLC/actualización).
- Una cuenta de Lanterna: **la creas tú** en <https://57.156.67.83/> con el **código de invitación**
  que Sagaz comparte con sus amigos.

## Pasos

1. **Descarga** el `.zip` desde [Releases → nightly-windows](../../releases/tag/nightly-windows)
   y descomprímelo en una carpeta tuya (por ejemplo `C:\Juegos\citron-lanterna`).
2. Dentro de esa carpeta, junto a `citron.exe`, **crea una carpeta llamada `user`**. Así este
   Citron guarda todo ahí y no se mezcla con otro emulador que ya tengas.
3. Abre `citron.exe` y, en el menú **Tools**:
   - **Install Decryption Keys**: elige tu `prod.keys`.
   - **Install Firmware**: elige el firmware de tu consola.
4. **Crea tu cuenta** en <https://57.156.67.83/>, desde la misma conexión en la que vas a jugar.
   - Pon el código de invitación, un nombre de usuario, tu correo y una contraseña. No se envía
     ningún correo.
5. Menú **Lanterna → Sign In**: escribe el **correo** y la **contraseña** de tu cuenta. Cuando el
   farol se encienda y te salude por tu nombre, ya está.
6. Abre el juego y entra en el modo online:
   - **SSBU**: En línea → Arenas.
   - **MK8D**: Juego en línea.

## En Android (versión de prueba)

Hace falta un teléfono, tablet o consola portátil con **Android 11 o superior, 64 bits (arm64) y
Vulkan**. Va mejor con un procesador Snapdragon de gama alta y 8 GB de RAM o más.

1. **Descarga** el `.apk` desde [Releases → nightly-android](../../releases/tag/nightly-android) y
   ábrelo en el teléfono. Android preguntará si confías en la app con la que lo abriste. Se instala
   aparte de cualquier otro Citron.
2. Sigue la guía inicial: tu `prod.keys`, tu firmware (en `.zip`) y la carpeta de tus juegos.
3. En **Ajustes → Lanterna**, revisa que diga "Conectado con Lanterna" e inicia sesión con tu
   **correo** y **contraseña**. Ahí también están tu código de amigo, tus amigos y las solicitudes.
4. Abre el juego y entra en el modo online, igual que en la PC.

- **Driver de la GPU** (Adreno 600, 700 y 800): **Ajustes → Explorador de drivers de GPU → Buscar
  driver**. Los descarga del GitHub de sus autores.
- **Online Deluxe** (en pruebas): la app lo ofrece cuando encuentra Smash. También está manteniendo
  pulsado el juego → **SSBU Online Deluxe**. Si Smash no arranca, apaga **SDMC** en los extras del
  juego.

Todavía no están en Android las partidas en la nube. Para pedir ayuda: **Ajustes → Compartir
registros de depuración**.

## Si algo falla

- **"Could not reach the Lanterna account server"**: no hay conexión o el servidor está apagado (si
  <https://57.156.67.83/> tampoco abre, avísale a Sagaz).
- **"Wrong e-mail or password"**: el correo o la contraseña están mal. Va el correo, no el nombre de
  usuario.
- **Smash se cierra después de instalar Online Deluxe junto con tus otros mods**: vuelve a instalarlo
  y elige **Move to a backup**.
- **Smash avisa de que a ARCropolis le faltan archivos** (o en Android se queda en negro): actualiza
  Citron y vuelve a instalar Online Deluxe.
- **Los controles responden tarde**: en **Emulation → Configure → Graphics**, deja **VSync Mode** en
  **Mailbox** (viene así de fábrica).
- Para pedir ayuda, manda el archivo de log: `user\log\citron_log.txt`.

## Qué cambia en esta versión

- **La cuenta** se conecta a `https://api.lanterna.test`, un nombre que solo existe dentro de este
  Citron y que apunta al servidor de Azure (57.156.67.83).
  - Esa conexión **solo confía en el certificado de Lanterna**. Su parte pública va dentro del
    programa; la clave privada nunca sale del PC de Sagaz.
  - No se instala nada en Windows ni en tu navegador.
- **El inicio de sesión** es con correo y contraseña dentro del emulador, sin navegador: un
  navegador no confía en el certificado de Lanterna.
- **Los ajustes de fábrica** traen la redirección a Lanterna activada, con el servidor
  57.156.67.83 y el NAT check en 57.156.58.131.
- Los cambios están en `src/web_service/lanterna_api.cpp`, `src/citron/lanterna_controller.cpp` y
  `src/common/settings.h`.

El chat, las partidas guardadas en la nube y otras funciones en línea pueden no funcionar en
este servidor de pruebas.
