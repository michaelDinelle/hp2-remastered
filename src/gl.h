// OpenGL 4.1 on a computer, OpenGL ES 3 on an iPad. They differ in a few names; everything else is written for both.
#pragma once
#define GL_SILENCE_DEPRECATION
#define GLES_SILENCE_DEPRECATION
#include "rt.h"
#if TARGET_OS_IPHONE
#include <OpenGLES/ES3/gl.h>
#include <OpenGLES/ES3/glext.h>
#define GLSL "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;\n"
#else
#include <OpenGL/gl3.h>
#define GLSL "#version 410 core\n"
#endif
