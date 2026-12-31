// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * OpenGL rendering of the emulated 3D hardware.
 *
 * Only the functions, types and constants shared by OpenGL 3.3 core and
 * OpenGL ES 3.0 that the renderers need, with the exceptions listed at
 * struct osd_gl_api. They are declared here to build
 * also without the OpenGL headers, and loaded at runtime from the context
 * of the video driver.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 */

#ifndef __OSDGL_H
#define __OSDGL_H

#include <stddef.h>

#ifdef _WIN32
#define OSD_GLAPI __stdcall
#else
#define OSD_GLAPI
#endif

typedef unsigned GLenum;
typedef unsigned GLuint;
typedef unsigned GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef double GLdouble;
typedef char GLchar;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_CONSTANT_ALPHA 0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004
#define GL_KEEP 0x1E00
#define GL_INCR 0x1E02
#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_DITHER 0x0BD0
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_STENCIL_BUFFER_BIT 0x0400
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_RGBA 0x1908
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE_MAX_LEVEL 0x813D
#define GL_MIRRORED_REPEAT 0x8370
#define GL_RGBA8 0x8058
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_TEXTURE0 0x84C0
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STREAM_DRAW 0x88E0
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41

/* return type, name without the gl prefix, arguments */
#define OSD_GL_FUNCTIONS(F) \
	F(void, ActiveTexture, (GLenum)) \
	F(void, AttachShader, (GLuint, GLuint)) \
	F(void, BindAttribLocation, (GLuint, GLuint, const GLchar*)) \
	F(void, BindBuffer, (GLenum, GLuint)) \
	F(void, BindFramebuffer, (GLenum, GLuint)) \
	F(void, BindRenderbuffer, (GLenum, GLuint)) \
	F(void, BindSampler, (GLuint, GLuint)) \
	F(void, BindTexture, (GLenum, GLuint)) \
	F(void, BindVertexArray, (GLuint)) \
	F(void, BlendColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(void, BlendEquationSeparate, (GLenum, GLenum)) \
	F(void, BlendFunc, (GLenum, GLenum)) \
	F(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
	F(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
	F(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
	F(GLenum, CheckFramebufferStatus, (GLenum)) \
	F(void, Clear, (GLbitfield)) \
	F(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(void, ClearDepth, (GLdouble)) \
	F(void, ClearDepthf, (GLfloat)) \
	F(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
	F(void, CompileShader, (GLuint)) \
	F(GLuint, CreateProgram, (void)) \
	F(GLuint, CreateShader, (GLenum)) \
	F(void, DeleteFramebuffers, (GLsizei, const GLuint*)) \
	F(void, DeleteShader, (GLuint)) \
	F(void, DeleteTextures, (GLsizei, const GLuint*)) \
	F(void, DepthFunc, (GLenum)) \
	F(void, DepthMask, (GLboolean)) \
	F(void, Disable, (GLenum)) \
	F(void, DisableVertexAttribArray, (GLuint)) \
	F(void, DrawArrays, (GLenum, GLint, GLsizei)) \
	F(void, DrawElements, (GLenum, GLsizei, GLenum, const void*)) \
	F(void, Enable, (GLenum)) \
	F(void, EnableVertexAttribArray, (GLuint)) \
	F(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
	F(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
	F(void, GenBuffers, (GLsizei, GLuint*)) \
	F(void, GenFramebuffers, (GLsizei, GLuint*)) \
	F(void, GenRenderbuffers, (GLsizei, GLuint*)) \
	F(void, GenSamplers, (GLsizei, GLuint*)) \
	F(void, GenTextures, (GLsizei, GLuint*)) \
	F(void, GenVertexArrays, (GLsizei, GLuint*)) \
	F(GLenum, GetError, (void)) \
	F(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	F(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
	F(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	F(void, GetShaderiv, (GLuint, GLenum, GLint*)) \
	F(const GLubyte*, GetString, (GLenum)) \
	F(GLint, GetUniformLocation, (GLuint, const GLchar*)) \
	F(void, InvalidateFramebuffer, (GLenum, GLsizei, const GLenum*)) \
	F(void, LinkProgram, (GLuint)) \
	F(void, PixelStorei, (GLenum, GLint)) \
	F(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
	F(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
	F(void, SamplerParameteri, (GLuint, GLenum, GLint)) \
	F(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
	F(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
	F(void, StencilFunc, (GLenum, GLint, GLuint)) \
	F(void, StencilOp, (GLenum, GLenum, GLenum)) \
	F(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
	F(void, TexParameteri, (GLenum, GLenum, GLint)) \
	F(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
	F(void, Uniform1f, (GLint, GLfloat)) \
	F(void, Uniform1i, (GLint, GLint)) \
	F(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
	F(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
	F(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(void, Uniform4fv, (GLint, GLsizei, const GLfloat*)) \
	F(void, UseProgram, (GLuint)) \
	F(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
	F(void, Viewport, (GLint, GLint, GLsizei, GLsizei))

/*
 * All the functions are available, with the exception of:
 * - InvalidateFramebuffer, that can be 0 in OpenGL 3.3.
 * - ClearDepth and ClearDepthf, the first only in OpenGL and the second only in
 *   OpenGL ES, and in OpenGL from 4.1. Use osd_gl_clear_depth().
 */
struct osd_gl_api {
#define F(ret, name, args) ret(OSD_GLAPI * name) args;
	OSD_GL_FUNCTIONS(F)
#undef F
	int is_es; /* OpenGL ES 3.0, otherwise OpenGL 3.3 core */
};

/* image to display, in the coordinates of the bitmap passed to VIDEO_UPDATE */
struct osd_gl_image {
	GLuint texture; /* 0 to display only the border color */
	int x, y, width, height; /* position in the bitmap */
	float u0, v0, u1, v1; /* area of the texture */
	UINT32 border; /* RGB color outside the image */
};

/*
 * Renderer of an emulated 3D hardware.
 * The functions are called by the OSD in the graphic thread, the only one
 * that uses OpenGL, while the emulation continues.
 */
struct osd_gl_renderer {
	/* create the objects in a new context, any previous object is lost, returns 0 on success */
	int (*start)(const struct osd_gl_api* gl);

	/* draw the queued work, and get the image to display */
	void (*render)(struct osd_gl_image* image);

	/*
	 * For the frames not displayed, or 0 if nothing is needed. The first is called in the
	 * emulation thread in place of VIDEO_UPDATE, and it can use video_update_async(). The
	 * second in place of render(). If the work of these frames is not lost, do it here,
	 * because the frameskip measures the time of each frame.
	 */
	void (*skip_update)(void);
	void (*skip)(void);
};

/*
 * Set the OpenGL renderer, or 0 to remove it. Call it in VIDEO_START, with
 * osd_gl_is_active(). The games that can use it declare
 * VIDEO_SUPPORTS_OPENGL in the machine driver.
 */
void osd_gl_renderer_set(const struct osd_gl_renderer* renderer);

/*
 * If the renderer is in use. The value is final after the video
 * initialization, and it never changes while the game runs.
 *
 * With the renderer in use, the bitmap of VIDEO_UPDATE is a layer drawn over
 * the image, and the pixels equal to OSD_GL_TRANSPARENT are not visible. The
 * OSD clears it after each frame. It always has 32 bits, also if the game
 * declares 15 bits, that are used only by the software rendering.
 */
int osd_gl_is_active(void);
#define OSD_GL_TRANSPARENT 0xff000000U

/* call the function skip_update of the renderer in use, if any */
void osd_gl_skip_update(void);

/*
 * Declare the rows, limits included, written in the bitmap of the layer.
 * The OSD draws and clears only them, so everything that writes the bitmap
 * must call it, else what it writes is not visible. It's always possible to
 * call it, and without the renderer in use it has no effect.
 */
void osd_gl_layer_write(int min_y, int max_y);

/*
 * Run a function in the graphic thread, that can use OpenGL, and wait for its
 * end. It's slow, as it waits also for the frame in progress. Call it only in
 * the emulation thread. Returns -1 if the renderer is not started yet.
 */
int osd_gl_run(void (*function)(void* arg), void* arg);

/*
 * Get the pixels of the video mode covered by a pixel of the bitmap, to draw
 * an image with the resolution of the video mode. It's from 1 to 4. Only for
 * the render function.
 */
void osd_gl_output_scale(float* scale_x, float* scale_y);

/*
 * Create a texture for the images rendered, attaching it as the color of a
 * framebuffer, that is left bound. If a texture is already attached, it is
 * replaced, keeping its image with the new size. Returns the texture.
 */
GLuint osd_gl_target_resize(const struct osd_gl_api* gl, GLuint framebuffer, GLuint texture, int texture_width, int texture_height, int width, int height);

/* set the depth used by Clear(), with the function available in the context */
void osd_gl_clear_depth(const struct osd_gl_api* gl, GLfloat depth);

/* build a program, the version and the precision are added to the sources; returns 0 on error */
GLuint osd_gl_program(const struct osd_gl_api* gl, const char* vertex, const char* fragment, const char* const* attributes);

#endif

