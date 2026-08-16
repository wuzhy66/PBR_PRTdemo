#version 330 core
out vec4 FragColor;
uniform vec3 lightColor;

void main()
{
    FragColor = vec4(max(lightColor, vec3(0.0)), 1.0);
}
