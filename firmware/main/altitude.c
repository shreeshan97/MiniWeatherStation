#include "altitude.h"

#include <math.h>

#include "app_config.h"

float pressure_to_altitude_m(float pressure_hpa)
{
    if (pressure_hpa <= 0.0f) {
        return 0.0f;
    }

    /* ISA: h = 44330 * (1 - (P / P0)^(R*L/g)) */
    return 44330.0f * (1.0f - powf(pressure_hpa / SEA_LEVEL_PRESSURE_HPA, 0.190295f));
}
