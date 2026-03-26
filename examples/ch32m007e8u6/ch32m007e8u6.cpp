#include "ch32fun.h"

#include "ch32m007e8u6_demo.h"

namespace
{
ch32m007e8u6::DemoApp App;
}

int main()
{
    SystemInit();
    App.setup();

    for (;;)
    {
        App.loop();
    }
}