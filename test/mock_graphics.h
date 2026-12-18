#ifndef MOCK_GRAPHICS_H
#define MOCK_GRAPHICS_H

#include "../Graphics.h"

class MockGraphics : public gbemu::IGraphics {
    unsigned char step(unsigned) override { return 0; }
    MOCK_METHOD1(get, unsigned char&(unsigned int));
    MOCK_CONST_METHOD1(get, const unsigned char&(unsigned int));

    unsigned char& operator[](unsigned int i) override { return get(i); }
    const unsigned char& operator[](unsigned int i) const override { return get(i); }

};

#endif
