#include "display.h"
#include <Fonts/TomThumb.h>
#include <string>

namespace
{
    uint16_t lineColor(const std::string &lineCode)
    {
        // WMATA map colors with red, blue, and silver tuned for this panel.
        if (lineCode == "RD") return MatrixPanel_I2S_DMA::color565(220, 0, 0);
        if (lineCode == "YL") return MatrixPanel_I2S_DMA::color565(255, 209, 0);
        if (lineCode == "GR") return MatrixPanel_I2S_DMA::color565(0, 177, 64);
        if (lineCode == "BL") return MatrixPanel_I2S_DMA::color565(0, 70, 220);
        if (lineCode == "OR") return MatrixPanel_I2S_DMA::color565(237, 139, 0);
        if (lineCode == "SV") return MatrixPanel_I2S_DMA::color565(128, 128, 128);
        return MatrixPanel_I2S_DMA::color565(64, 64, 64);
    }
}

Display::Display(MatrixPanel_I2S_DMA &panel)
    : panel(panel) {}

void Display::init()
{
    panel.setRotation(2); // The panel is mounted upside down.
    panel.setBrightness8(128); // Low brightness, range 0–255
    panel.clearScreen();
    panel.setFont(&TomThumb);
    panel.setTextSize(1);
    panel.setTextWrap(false);
}

void Display::showSplash(const char *status)
{
    clear();
    panel.setTextColor(panel.color565(255, 174, 66));
    printCentered("WMATA BOARD", 12);
    panel.setTextColor(panel.color565(255, 255, 255));
    printCentered(status, 23);
}

void Display::printCentered(const char *text, int y)
{
    int16_t x1, y1;
    uint16_t w, h;
    panel.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
    panel.setCursor((boardWidth - w) / 2 - x1, y);
    panel.print(text);
}

void Display::printHeader(bool stale)
{
    panel.setTextColor(panel.color565(255, 0, 0));
    panel.setCursor(0, rowHeight);
    panel.print("LN   DEST");
    std::string minString = stale ? "*MIN" : "MIN";
    rightAlign(minString, rowHeight);
    panel.print(minString.c_str());
}

void Display::printRow(int row, const std::string &lineCode, std::string dest, std::string time)
{
    int rowY = rowSpacing * row;
    panel.fillRect(0, rowY, 3, rowHeight, lineColor(lineCode));
    panel.setTextColor(panel.color565(255, 174, 66));
    panel.setCursor(10, rowY + rowHeight);
    panel.print(dest.c_str());
    rightAlign(time, rowY + rowHeight);
    panel.print(time.c_str());
}

void Display::rightAlign(std::string s, int y)
{
    int16_t x1, y1;
    uint16_t w, h;
    panel.getTextBounds(s.c_str(), 0, 0, &x1, &y1, &w, &h);
    panel.setCursor(boardWidth - w, y);
}

void Display::clear()
{
    panel.clearScreen();
}
