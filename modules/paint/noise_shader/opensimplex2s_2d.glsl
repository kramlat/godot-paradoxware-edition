// Ported from the C++ of the same version, which Godot runs: the GLSL original
// works out the two outer points differently and does not give the same noise.
float _fnlSingleOpenSimplex2S2D(int seed, float x, float y)
{
    const float SQRT3 = 1.7320508075688772935274463415059;
    const float G2 = (3.f - SQRT3) / 6.f;

    int i = _fnlFastFloor(x);
    int j = _fnlFastFloor(y);
    float xi = x - float(i);
    float yi = y - float(j);

    i *= PRIME_X;
    j *= PRIME_Y;
    int i1 = i + PRIME_X;
    int j1 = j + PRIME_Y;

    float t = (xi + yi) * G2;
    float x0 = xi - t;
    float y0 = yi - t;

    float a0 = (2.f / 3.f) - x0 * x0 - y0 * y0;
    float value = (a0 * a0) * (a0 * a0) * _fnlGradCoord2D(seed, i, j, x0, y0);

    float a1 = (2.f * (1.f - 2.f * G2) * (1.f / G2 - 2.f)) * t + ((-2.f * (1.f - 2.f * G2) * (1.f - 2.f * G2)) + a0);
    float x1 = x0 - (1.f - 2.f * G2);
    float y1 = y0 - (1.f - 2.f * G2);
    value += (a1 * a1) * (a1 * a1) * _fnlGradCoord2D(seed, i1, j1, x1, y1);

    // The third and fourth points: where they are, and which lattice cell.
    float xmyi = xi - yi;
    int i2; int j2; int i3; int j3;
    float x2; float y2; float x3; float y3;
    if (t > G2)
    {
        if (xi + xmyi > 1.f)
        {
            x2 = x0 + (3.f * G2 - 2.f); y2 = y0 + (3.f * G2 - 1.f);
            i2 = i + (PRIME_X << 1); j2 = j + PRIME_Y;
        }
        else
        {
            x2 = x0 + G2; y2 = y0 + (G2 - 1.f);
            i2 = i; j2 = j + PRIME_Y;
        }
        if (yi - xmyi > 1.f)
        {
            x3 = x0 + (3.f * G2 - 1.f); y3 = y0 + (3.f * G2 - 2.f);
            i3 = i + PRIME_X; j3 = j + (PRIME_Y << 1);
        }
        else
        {
            x3 = x0 + (G2 - 1.f); y3 = y0 + G2;
            i3 = i + PRIME_X; j3 = j;
        }
    }
    else
    {
        if (xi + xmyi < 0.f)
        {
            x2 = x0 + (1.f - G2); y2 = y0 - G2;
            i2 = i - PRIME_X; j2 = j;
        }
        else
        {
            x2 = x0 + (G2 - 1.f); y2 = y0 + G2;
            i2 = i + PRIME_X; j2 = j;
        }
        if (yi < xmyi)
        {
            x3 = x0 - G2; y3 = y0 - (G2 - 1.f);
            i3 = i; j3 = j - PRIME_Y;
        }
        else
        {
            x3 = x0 + G2; y3 = y0 + (G2 - 1.f);
            i3 = i; j3 = j + PRIME_Y;
        }
    }

    float a2 = (2.f / 3.f) - x2 * x2 - y2 * y2;
    if (a2 > 0.f)
    {
        value += (a2 * a2) * (a2 * a2) * _fnlGradCoord2D(seed, i2, j2, x2, y2);
    }
    float a3 = (2.f / 3.f) - x3 * x3 - y3 * y3;
    if (a3 > 0.f)
    {
        value += (a3 * a3) * (a3 * a3) * _fnlGradCoord2D(seed, i3, j3, x3, y3);
    }

    return value * 18.24196194486065;
}
