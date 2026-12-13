%:define D 4
%:define CAT(a, b) a %:%: b
%:define STR(x) %:x
int v<:D:> = <% 1, 2 %>;
CAT(x, y)
STR(<:)
STR(%:)
