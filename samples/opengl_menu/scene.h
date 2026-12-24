/*
 * The 3D scene of the OpenGL menu sample: boats on a sea, in plain OpenGL. It
 * takes the place of the renderer of a game, and knows nothing of Rakit UI.
 */
#ifndef RAKIT_UI_SAMPLE_OPENGL_SCENE_H
#define RAKIT_UI_SAMPLE_OPENGL_SCENE_H

typedef struct scene scene;

/* Makes the scene in the current context of SDL: OpenGL 3.3 core, or with
 * `is_es` OpenGL ES 3.0. Gives NULL on failure. */
scene* scene_create(int is_es);

void scene_destroy(scene* target);

/* Clears the current framebuffer and draws the scene at `time` seconds. It
 * sets the state that it needs and does not put it back, as many games do. */
void scene_draw(const scene* target, int width, int height, float time);

#endif
