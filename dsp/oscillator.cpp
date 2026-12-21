#include <math.h>
#include "oscillator.h"

Oscillator::Oscillator(double sampleRate, double Frequency)
{

    _frequency = Frequency;
    _sampleRate = sampleRate;
    double anglePerSample = 2.0 * M_PI * _frequency / _sampleRate;

    _rotation = cpx_typef((float)cos(anglePerSample), (float)sin(anglePerSample));

    // same first sample as the original table version
    _vector = _rotation;
    renorm = 0;
}

Oscillator::~Oscillator()
{
}

void Oscillator::tick()
{
    // recursive rotation; renormalise the amplitude regularly (replaces a 1-second lookup table)
    _vector *= _rotation;
    if(++renorm == 64)
    {
        float norm = 1.5f - 0.5f*(_vector.real()*_vector.real()+_vector.imag()*_vector.imag());
        _vector = _vector * norm;
        renorm = 0;
    }
}
