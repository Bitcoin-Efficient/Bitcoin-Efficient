// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2020 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <util/moneystr.h>

#include <tinyformat.h>
#include <util/strencodings.h>
#include <util/string.h>

#include <atomic>

static std::atomic<bool> g_btce_unit{true};

MoneyUnit GetMoneyUnit()
{
    return g_btce_unit ? MoneyUnit{BTCE_COIN, BTCE_DECIMALS} : MoneyUnit{COIN, 8};
}

void SelectMoneyUnit(bool btce)
{
    g_btce_unit = btce;
}

/** The digits of |n| in the unit, without a sign. */
static std::string MoneyDigits(CAmount n, const MoneyUnit& unit)
{
    // Note: not using straight sprintf here because we do NOT want
    // localized number formatting.
    int64_t quotient = n / unit.coin;
    int64_t remainder = n % unit.coin;
    if (n < 0) {
        quotient = -quotient;
        remainder = -remainder;
    }
    std::string fraction = strprintf("%d", remainder);
    fraction.insert(0, unit.decimals - fraction.size(), '0');
    return strprintf("%d.%s", quotient, fraction);
}

std::string FormatMoneyFixed(CAmount n, const MoneyUnit& unit)
{
    return (n < 0 ? "-" : "") + MoneyDigits(n, unit);
}

std::string FormatMoney(const CAmount n)
{
    std::string str = MoneyDigits(n, GetMoneyUnit());

    // Right-trim excess zeros before the decimal point:
    int nTrim = 0;
    for (int i = str.size()-1; (str[i] == '0' && IsDigit(str[i-2])); --i)
        ++nTrim;
    if (nTrim)
        str.erase(str.size()-nTrim, nTrim);

    if (n < 0)
        str.insert((unsigned int)0, 1, '-');
    return str;
}


bool ParseMoney(const std::string& money_string, CAmount& nRet)
{
    if (!ValidAsCString(money_string)) {
        return false;
    }
    const std::string str = TrimString(money_string);
    if (str.empty()) {
        return false;
    }
    const MoneyUnit unit = GetMoneyUnit();

    std::string strWhole;
    int64_t nUnits = 0;
    const char* p = str.c_str();
    for (; *p; p++)
    {
        if (*p == '.')
        {
            p++;
            int64_t nMult = unit.coin / 10;
            while (IsDigit(*p) && (nMult > 0))
            {
                nUnits += nMult * (*p++ - '0');
                nMult /= 10;
            }
            break;
        }
        if (IsSpace(*p))
            return false;
        if (!IsDigit(*p))
            return false;
        strWhole.insert(strWhole.end(), *p);
    }
    if (*p) {
        return false;
    }
    if (strWhole.size() > size_t(18 - unit.decimals)) // guard against 63 bit overflow
        return false;
    if (nUnits < 0 || nUnits > unit.coin)
        return false;
    int64_t nWhole = atoi64(strWhole);
    CAmount nValue = nWhole * unit.coin + nUnits;

    nRet = nValue;
    return true;
}
