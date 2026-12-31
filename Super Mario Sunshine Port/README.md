# 🌴 Super Mario Sunshine para PS3

Port **en desarrollo** de *Super Mario Sunshine* para PlayStation 3, hecho a partir de la decompilación del juego, por **VIDEOGAMES SCZ**.

Aquí tienes el **código fuente**. No incluye el juego ni ningún archivo de Nintendo.

## 📺 Visita el canal
👉 **[VIDEOGAMES SCZ](https://www.youtube.com/@Videogamesscz)**

---

## 📂 Contenido

| Carpeta | Descripción |
| :--- | :--- |
| **ps3** | 🎮 Parte propia de PS3: gráficos (RSX), audio, mando, arranque y scripts de compilación. |
| **ps3stage** | 🧩 Código del juego (decompilación) y capa de plataforma del port de PC. |
| **bt** | 🧪 Banco de pruebas para probar el juego fuera de la consola. |

---

## 💿 Qué necesitas
- PS3 con **HEN** o CFW.
- **Tu propia copia** del juego, versión USA (`GMSE01`), en formato `.iso` o `.gcm`, dentro de la carpeta `USRDIR` de la app.

## 🛠️ Compilar
Se usa **ps3toolchain / PSL1GHT**. Los scripts de `ps3` (`build.py`, `link.sh`, `pkg.sh`) tienen rutas fijas: cámbialas por las de tu equipo.

---

## 🙏 Créditos
- [sms-pc-port](https://github.com/chasem-dev/sms-pc-port) (MIT, ver `LICENSE.sms-pc-port`) y su [decompilación](https://github.com/chasem-dev/sms-english), basada en [doldecomp/sms](https://github.com/doldecomp/sms).
- Renderizador RSX tomado de [Pikmin-PS3-Port](https://github.com/MattyKen619/Pikmin-PS3-Port) (CC0).
- [PSL1GHT](https://github.com/ps3dev/PSL1GHT).

## ⚠️ Aviso legal
Proyecto de aficionado, sin relación con Nintendo ni con Sony. *Super Mario Sunshine* es propiedad de Nintendo. Úsalo bajo tu propia responsabilidad y con tu propia copia del juego.

---
*Hecho con ❤️ por Videogames SCZ*
