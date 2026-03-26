#include "ch32fun.h"

#include "ch32m007e8u6_demo.h"

int main()
{
    SystemInit();
    ch32m007e8u6::DemoApp app;
    app.setup();

    for (;;)
    {
        app.loop();
    }
}