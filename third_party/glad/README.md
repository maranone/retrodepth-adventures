# GLAD

Generated GLAD 0.1.36 OpenGL 4.3 core loader. 4.3 is the desktop level the
shared Quest renderer (`app/src/main/cpp/gles_renderer.*`) needs: SSBOs,
explicit uniform locations, `glMemoryBarrier` and `glTexStorage3D`, matching
what GLES 3.1 gives it on Quest.

Regenerate with:

```
pip install glad==0.1.36
python -m glad --profile core --api gl=4.3 --generator c --spec gl \
    --extensions GL_EXT_texture_filter_anisotropic --out-path third_party/glad
```
