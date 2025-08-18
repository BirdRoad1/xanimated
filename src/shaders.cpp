#include "shaders.h"

Shaders::Shaders()
{
	fragShader = glCreateShader(GL_FRAGMENT_SHADER);

	glShaderSource(fragShader, 1, &fragShaderSource, NULL);
	glCompileShader(fragShader);

	vertexShader = glCreateShader(GL_VERTEX_SHADER);

	glShaderSource(vertexShader, 1, &vertexShaderSource, NULL);
	glCompileShader(vertexShader);

	program = glCreateProgram();
	glAttachShader(program, fragShader);
	glAttachShader(program, vertexShader);
	glLinkProgram(program);

	glDeleteShader(fragShader);
	glDeleteShader(vertexShader);
}

Shaders::~Shaders()
{
	glDeleteProgram(program);
}

int Shaders::getProgram()
{
	return program;
}

const char *Shaders::vertexShaderSource = R"hlsl(
#version 330 core
	
void main()
{
	if (gl_VertexID == 1) {
		gl_Position = vec4(-4, 4, 0, 1.0);
	} else if (gl_VertexID == 2) {
		gl_Position = vec4(-4, -4, 0, 1.0);
	} else {
		gl_Position = vec4(4, 0, 0, 1.0);
	}
}
)hlsl";

const char *Shaders::fragShaderSource = R"hlsl(
#version 400

uniform sampler2D rgb;

void main()
{
	ivec2 size = textureSize(rgb, 0);
	ivec2 ij = ivec2(gl_FragCoord.x, size.y - gl_FragCoord.y);
	vec4 pixelRGB = texelFetch(rgb, clamp(ij, ivec2(0), size), 0);
	
	gl_FragColor = vec4(pixelRGB.x, pixelRGB.y, pixelRGB.z, 1.0);
}
)hlsl";