#ifndef ORDERLOCATION_H
#define ORDERLOCATION_H

#include "Order.h"

struct OrderLocation
{
    Side side = Side::BUY;
    int price = 0;
};

#endif
