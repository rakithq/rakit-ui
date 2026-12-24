/* The 3D scene of the OpenGL menu sample. See scene.h. */
#include "scene.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <stddef.h>

/* The OpenGL functions of the scene: FUNCTION(result, name, arguments). */
#define SCENE_FUNCTIONS(FUNCTION)                                                                  \
    FUNCTION(void, AttachShader, (GLuint program, GLuint shader))                                  \
    FUNCTION(void, BindBuffer, (GLenum target, GLuint buffer))                                     \
    FUNCTION(void, BindVertexArray, (GLuint array))                                                \
    FUNCTION(void, BufferData, (GLenum target, GLsizeiptr size, const void* data, GLenum usage))   \
    FUNCTION(void, Clear, (GLbitfield mask))                                                       \
    FUNCTION(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a))                       \
    FUNCTION(void, CompileShader, (GLuint shader))                                                 \
    FUNCTION(GLuint, CreateProgram, (void))                                                        \
    FUNCTION(GLuint, CreateShader, (GLenum type))                                                  \
    FUNCTION(void, DeleteBuffers, (GLsizei count, const GLuint* buffers))                          \
    FUNCTION(void, DeleteProgram, (GLuint program))                                                \
    FUNCTION(void, DeleteShader, (GLuint shader))                                                  \
    FUNCTION(void, DeleteVertexArrays, (GLsizei count, const GLuint* arrays))                      \
    FUNCTION(void, Disable, (GLenum state))                                                        \
    FUNCTION(void, DrawArrays, (GLenum mode, GLint first, GLsizei count))                          \
    FUNCTION(void, Enable, (GLenum state))                                                         \
    FUNCTION(void, EnableVertexAttribArray, (GLuint index))                                        \
    FUNCTION(void, GenBuffers, (GLsizei count, GLuint * buffers))                                  \
    FUNCTION(void, GenVertexArrays, (GLsizei count, GLuint * arrays))                              \
    FUNCTION(void, GetProgramiv, (GLuint program, GLenum name, GLint * value))                     \
    FUNCTION(GLint, GetUniformLocation, (GLuint program, const char* name))                        \
    FUNCTION(void, LinkProgram, (GLuint program))                                                  \
    FUNCTION(void, ShaderSource,                                                                   \
             (GLuint shader, GLsizei count, const char* const* strings, const GLint* lengths))     \
    FUNCTION(void, Uniform1f, (GLint location, GLfloat x))                                         \
    FUNCTION(void, Uniform3f, (GLint location, GLfloat x, GLfloat y, GLfloat z))                   \
    FUNCTION(void, UniformMatrix4fv,                                                               \
             (GLint location, GLsizei count, GLboolean transpose, const GLfloat* values))          \
    FUNCTION(void, UseProgram, (GLuint program))                                                   \
    FUNCTION(void, VertexAttribPointer,                                                            \
             (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,         \
              const void* offset))                                                                 \
    FUNCTION(void, Viewport, (GLint x, GLint y, GLsizei width, GLsizei height))

#define SCENE_FIELD(result, name, arguments) result(APIENTRY* name) arguments;

/* The sea is a grid of this many squares on each side. */
#define SEA_SQUARES 96
/* The value of a macro as text, for the shaders. */
#define SCENE_STRING(value) SCENE_STRING_OF(value)
#define SCENE_STRING_OF(value) #value
#define BOAT_COUNT 3
#define MAX_BOAT_VERTICES 256

typedef struct boat_vertex {
    float position[3];
    float color[3];
} boat_vertex;

typedef struct scene_program {
    GLuint name;
    GLint view_projection;
    GLint eye;
    GLint time;
    /* Of the boats: x, z and the direction in radians. */
    GLint boat;
} scene_program;

struct scene {
    SCENE_FUNCTIONS(SCENE_FIELD)
    scene_program sea;
    scene_program boats;
    /* The sea has no vertex buffer: its shader makes the grid. */
    GLuint sea_array;
    GLuint boat_array;
    GLuint boat_buffer;
    int boat_vertices;
};

/* ---- The shaders ---- */

/* The height of the sea: both vertex shaders use it. */
static const char wave_text[] =
    "uniform mat4 view_projection;\n"
    "uniform float time;\n"
    "out vec3 world;\n"
    "out vec3 color;\n"
    "float wave(vec2 p) {\n"
    "    return 0.32 * sin(p.x * 0.45 + time * 1.1) + 0.22 * sin(p.y * 0.7 - time * 0.9)\n"
    "         + 0.12 * sin((p.x + p.y) * 1.3 + time * 1.7);\n"
    "}\n";

/* Makes two triangles for each square of the grid. */
static const char sea_text[] = "const int side = " SCENE_STRING(
    SEA_SQUARES) ";\n"
                 "const float squares = float(side);\n"
                 "void main() {\n"
                 "    int corner = gl_VertexID % 6;\n"
                 "    int square = gl_VertexID / 6;\n"
                 "    vec2 cell = vec2(float(square % side), float(square / side));\n"
                 "    if (corner == 1 || corner == 2 || corner == 4) { cell.y += 1.0; }\n"
                 "    if (corner == 2 || corner == 4 || corner == 5) { cell.x += 1.0; }\n"
                 "    vec2 p = (cell / squares - 0.5) * 110.0;\n"
                 "    world = vec3(p.x, wave(p), p.y);\n"
                 "    color = vec3(0.06, 0.27, 0.40);\n"
                 "    gl_Position = view_projection * vec4(world, 1.0);\n"
                 "}\n";

/* Turns a boat to its direction and moves it with the waves. */
static const char boat_text[] = "layout(location = 0) in vec3 position;\n"
                                "layout(location = 1) in vec3 vertex_color;\n"
                                "uniform vec3 boat;\n"
                                "void main() {\n"
                                "    vec2 along = vec2(cos(boat.z), sin(boat.z));\n"
                                "    vec2 across = vec2(-along.y, along.x);\n"
                                "    float front = wave(boat.xy + along * 1.5);\n"
                                "    float back = wave(boat.xy - along * 1.5);\n"
                                "    float lean = 0.12 * sin(time * 0.8 + boat.x);\n"
                                "    vec3 p = position;\n"
                                "    p.z += p.y * lean;\n"
                                "    p.y += mix(back, front, position.x / 3.0 + 0.5);\n"
                                "    world = vec3(boat.x, p.y, boat.y);\n"
                                "    world.xz += along * p.x + across * p.z;\n"
                                "    color = vertex_color;\n"
                                "    gl_Position = view_projection * vec4(world, 1.0);\n"
                                "}\n";

/* Flat light: each triangle has one normal. The far parts fade to the sky. */
static const char light_text[] =
    "uniform vec3 eye;\n"
    "in vec3 world;\n"
    "in vec3 color;\n"
    "out vec4 pixel;\n"
    "void main() {\n"
    "    vec3 normal = normalize(cross(dFdx(world), dFdy(world)));\n"
    "    vec3 to_eye = normalize(eye - world);\n"
    "    vec3 sun = normalize(vec3(-0.5, 0.6, 0.45));\n"
    "    if (dot(normal, to_eye) < 0.0) { normal = -normal; }\n"
    "    float light = max(dot(normal, sun), 0.0);\n"
    "    float shine = pow(max(dot(reflect(-sun, normal), to_eye), 0.0), 24.0);\n"
    "    vec3 lit = color * (0.55 + 0.9 * light) + vec3(1.0, 0.6, 0.3) * shine * 0.6;\n"
    "    float fog = smoothstep(18.0, 52.0, distance(eye, world));\n"
    "    pixel = vec4(mix(lit, vec3(0.16, 0.28, 0.42), fog), 1.0);\n"
    "}\n";

static GLuint create_shader(const scene* target, int is_es, GLenum type, const char* first,
                            const char* second) {
    const char* strings[3];
    const GLuint shader = target->CreateShader(type);
    strings[0] = is_es ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                       : "#version 330 core\n";
    strings[1] = first;
    strings[2] = second;
    target->ShaderSource(shader, 3, strings, NULL);
    target->CompileShader(shader);
    return shader;
}

/* Gives 0 when a shader does not compile or the program does not link. */
static int create_program(const scene* target, int is_es, const char* vertex_text,
                          scene_program* out) {
    const GLuint vertex = create_shader(target, is_es, GL_VERTEX_SHADER, wave_text, vertex_text);
    const GLuint fragment = create_shader(target, is_es, GL_FRAGMENT_SHADER, light_text, "");
    GLint linked = 0;
    out->name = target->CreateProgram();
    target->AttachShader(out->name, vertex);
    target->AttachShader(out->name, fragment);
    target->LinkProgram(out->name);
    target->DeleteShader(vertex);
    target->DeleteShader(fragment);
    target->GetProgramiv(out->name, GL_LINK_STATUS, &linked);
    out->view_projection = target->GetUniformLocation(out->name, "view_projection");
    out->eye = target->GetUniformLocation(out->name, "eye");
    out->time = target->GetUniformLocation(out->name, "time");
    out->boat = target->GetUniformLocation(out->name, "boat");
    return linked;
}

/* ---- The boat ---- */

typedef struct boat_shape {
    boat_vertex vertices[MAX_BOAT_VERTICES];
    int count;
} boat_shape;

static void add_triangle(boat_shape* shape, const float a[3], const float b[3], const float c[3],
                         const float color[3]) {
    const float* corners[3];
    int i;
    corners[0] = a;
    corners[1] = b;
    corners[2] = c;
    for (i = 0; i < 3; ++i) {
        SDL_memcpy(shape->vertices[shape->count].position, corners[i], sizeof(float) * 3);
        SDL_memcpy(shape->vertices[shape->count].color, color, sizeof(float) * 3);
        ++shape->count;
    }
}

/* Adds a triangle that shows from both sides. */
static void add_sail(boat_shape* shape, const float a[3], const float b[3], const float c[3],
                     const float color[3]) {
    add_triangle(shape, a, b, c, color);
    add_triangle(shape, a, c, b, color);
}

/* Adds a box from x0 to x1. Its section goes from `half_low` at y0 to
 * `half_high` at y1, and its front end is narrower by `front`. */
static void add_box(boat_shape* shape, const float x[2], const float y[2], float half_low,
                    float half_high, float front, const float color[3]) {
    /* The corners of each side, counterclockwise from outside. A corner has
     * bit 0 for the front, bit 1 for the top and bit 2 for positive z. */
    static const int sides[6][4] = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7},
                                    {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
    float corners[8][3];
    int i;
    for (i = 0; i < 8; ++i) {
        const int is_front = i & 1;
        const int is_top = (i >> 1) & 1;
        const float half = (is_top ? half_high : half_low) * (is_front ? front : 1.0f);
        corners[i][0] = x[is_front];
        corners[i][1] = y[is_top];
        corners[i][2] = (i & 4) != 0 ? half : -half;
    }
    for (i = 0; i < 6; ++i) {
        const int* side = sides[i];
        add_triangle(shape, corners[side[0]], corners[side[1]], corners[side[2]], color);
        add_triangle(shape, corners[side[0]], corners[side[2]], corners[side[3]], color);
    }
}

static void make_boat(boat_shape* shape) {
    static const float wood[3] = {0.42f, 0.20f, 0.10f};
    static const float deck[3] = {0.70f, 0.48f, 0.28f};
    static const float cloth[3] = {0.92f, 0.88f, 0.80f};
    static const float orange[3] = {0.98f, 0.45f, 0.09f};
    static const float hull_x[2] = {-1.5f, 1.7f};
    static const float hull_y[2] = {-0.35f, 0.45f};
    static const float deck_x[2] = {-1.1f, -0.3f};
    static const float deck_y[2] = {0.45f, 0.85f};
    static const float mast_x[2] = {0.15f, 0.27f};
    static const float mast_y[2] = {0.45f, 3.9f};
    static const float top[3] = {0.12f, 3.7f, 0.0f};
    static const float low[3] = {0.12f, 0.9f, 0.0f};
    static const float back[3] = {-1.6f, 1.0f, 0.35f};
    static const float jib_top[3] = {0.3f, 3.2f, 0.0f};
    static const float jib_low[3] = {0.3f, 0.9f, 0.15f};
    static const float bow[3] = {1.65f, 0.6f, 0.0f};
    shape->count = 0;
    add_box(shape, hull_x, hull_y, 0.35f, 0.65f, 0.15f, wood);
    add_box(shape, deck_x, deck_y, 0.4f, 0.35f, 1.0f, deck);
    add_box(shape, mast_x, mast_y, 0.06f, 0.04f, 1.0f, deck);
    add_sail(shape, low, top, back, cloth);
    add_sail(shape, jib_low, bow, jib_top, orange);
}

/* ---- The camera ---- */

static void normalize(float v[3]) {
    const float length = SDL_sqrtf((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
    v[0] /= length;
    v[1] /= length;
    v[2] /= length;
}

static void cross(const float a[3], const float b[3], float out[3]) {
    out[0] = (a[1] * b[2]) - (a[2] * b[1]);
    out[1] = (a[2] * b[0]) - (a[0] * b[2]);
    out[2] = (a[0] * b[1]) - (a[1] * b[0]);
}

static float dot(const float a[3], const float b[3]) {
    return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}

/* Makes the matrix of a camera at `eye` that looks at `center`, with a view of
 * about 45 degrees. OpenGL has the columns of a matrix one after the other. */
static void make_camera(const float eye[3], const float center[3], float aspect, float out[16]) {
    const float zoom = 2.4f;
    const float near_plane = 0.5f;
    const float far_plane = 160.0f;
    const float depth_scale = (far_plane + near_plane) / (near_plane - far_plane);
    const float depth_offset = 2.0f * far_plane * near_plane / (near_plane - far_plane);
    const float up[3] = {0.0f, 1.0f, 0.0f};
    float forward[3];
    float right[3];
    float above[3];
    int i;
    for (i = 0; i < 3; ++i) {
        forward[i] = center[i] - eye[i];
    }
    normalize(forward);
    cross(forward, up, right);
    normalize(right);
    cross(right, forward, above);
    for (i = 0; i < 3; ++i) {
        out[(i * 4) + 0] = right[i] * zoom / aspect;
        out[(i * 4) + 1] = above[i] * zoom;
        out[(i * 4) + 2] = -forward[i] * depth_scale;
        out[(i * 4) + 3] = forward[i];
    }
    out[12] = -dot(right, eye) * zoom / aspect;
    out[13] = -dot(above, eye) * zoom;
    out[14] = (dot(forward, eye) * depth_scale) + depth_offset;
    out[15] = -dot(forward, eye);
}

/* ---- The scene ---- */

scene* scene_create(int is_es) {
    scene* made = (scene*)SDL_calloc(1, sizeof(scene));
    boat_shape boat;
    if (made == NULL) {
        return NULL;
    }
#define SCENE_LOAD(result, name, arguments)                                                        \
    made->name = (result(APIENTRY*) arguments)SDL_GL_GetProcAddress("gl" #name);                   \
    if (made->name == NULL) {                                                                      \
        SDL_free(made);                                                                            \
        return NULL;                                                                               \
    }
    SCENE_FUNCTIONS(SCENE_LOAD)
#undef SCENE_LOAD
    if (!create_program(made, is_es, sea_text, &made->sea) ||
        !create_program(made, is_es, boat_text, &made->boats)) {
        scene_destroy(made);
        return NULL;
    }
    make_boat(&boat);
    made->boat_vertices = boat.count;
    made->GenVertexArrays(1, &made->sea_array);
    made->GenVertexArrays(1, &made->boat_array);
    made->GenBuffers(1, &made->boat_buffer);
    made->BindVertexArray(made->boat_array);
    made->BindBuffer(GL_ARRAY_BUFFER, made->boat_buffer);
    made->BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)boat.count * sizeof(boat_vertex)),
                     boat.vertices, GL_STATIC_DRAW);
    made->EnableVertexAttribArray(0);
    made->VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(boat_vertex),
                              (const void*)offsetof(boat_vertex, position));
    made->EnableVertexAttribArray(1);
    made->VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(boat_vertex),
                              (const void*)offsetof(boat_vertex, color));
    return made;
}

void scene_destroy(scene* target) {
    if (target == NULL) {
        return;
    }
    target->DeleteProgram(target->sea.name);
    target->DeleteProgram(target->boats.name);
    target->DeleteVertexArrays(1, &target->sea_array);
    target->DeleteVertexArrays(1, &target->boat_array);
    target->DeleteBuffers(1, &target->boat_buffer);
    SDL_free(target);
}

static void use_program(const scene* target, const scene_program* program, const float camera[16],
                        const float eye[3], float time) {
    target->UseProgram(program->name);
    target->UniformMatrix4fv(program->view_projection, 1, GL_FALSE, camera);
    target->Uniform3f(program->eye, eye[0], eye[1], eye[2]);
    target->Uniform1f(program->time, time);
}

void scene_draw(const scene* target, int width, int height, float time) {
    /* The circle that each boat sails: its center, its radius and the place
     * of the boat at the start. */
    static const float circles[BOAT_COUNT][4] = {
        {0.4f, -1.5f, 5.0f, 0.6f}, {8.0f, -9.0f, 7.0f, 2.4f}, {-9.0f, -16.0f, 8.0f, 4.4f}};
    const float turn = 0.5f + (0.05f * time);
    const float eye[3] = {15.0f * SDL_sinf(turn), 5.5f, 15.0f * SDL_cosf(turn)};
    const float center[3] = {0.0f, 1.2f, 0.0f};
    float camera[16];
    int i;
    make_camera(eye, center, (float)width / (float)height, camera);
    target->Viewport(0, 0, width, height);
    target->Disable(GL_SCISSOR_TEST);
    target->Disable(GL_BLEND);
    target->Enable(GL_DEPTH_TEST);
    target->Enable(GL_CULL_FACE);
    target->ClearColor(0.16f, 0.28f, 0.42f, 1.0f);
    target->Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    use_program(target, &target->sea, camera, eye, time);
    target->BindVertexArray(target->sea_array);
    target->DrawArrays(GL_TRIANGLES, 0, SEA_SQUARES * SEA_SQUARES * 6);

    use_program(target, &target->boats, camera, eye, time);
    target->BindVertexArray(target->boat_array);
    for (i = 0; i < BOAT_COUNT; ++i) {
        const float* circle = circles[i];
        const float angle = circle[3] + (time * 1.2f / circle[2]);
        target->Uniform3f(target->boats.boat, circle[0] + (circle[2] * SDL_cosf(angle)),
                          circle[1] + (circle[2] * SDL_sinf(angle)), angle + (SDL_PI_F / 2.0f));
        target->DrawArrays(GL_TRIANGLES, 0, target->boat_vertices);
    }
}
