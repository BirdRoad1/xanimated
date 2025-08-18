#include <GL/glew.h>
#include <GL/glx.h>
#include <GL/gl.h>

class Shaders
{
private:
	static const char *vertexShaderSource;
	static const char *fragShaderSource;

	unsigned int fragShader;
	unsigned int vertexShader;
	int program;
public:
	Shaders();
	~Shaders();
	int getProgram();
};