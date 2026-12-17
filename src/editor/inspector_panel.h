#pragma once

#include <string>

class Editor;

// Numbers for the selected bone, attachment swaps per slot, and IK bend directions.
class InspectorPanel
{
public:
   void draw(Editor& editor);
};

// Saved poses: store the current pose, key a stored one, or blend halfway towards it.
class PoseLibraryPanel
{
public:
   void draw(Editor& editor);

private:
   char _name[64] = "pose";
};

struct ExportReport;

// Export settings, the reference sheet, and the result of the last export.
class ExportPanel
{
public:
   void draw(Editor& editor);
   void setLastReport(const ExportReport& report);

private:
   int _written = -1;
   std::string _lastError;
};
