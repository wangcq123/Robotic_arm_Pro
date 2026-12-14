# UI Control Console Specification

## ADDED Requirements

### Requirement: Global console layout

The HMI SHALL present a shared horizontal seven-step workflow above the central page area and SHALL NOT duplicate it in a permanent right column.

#### Scenario: Navigate all modules

- **GIVEN** any of the eight business pages is visible
- **WHEN** the operator views the workflow or switches pages
- **THEN** the same workflow state and its refresh, back and restart controls remain visible
- **AND** the workflow panel stays inside the central content area

### Requirement: Dashboard information hierarchy

The dashboard SHALL prioritize the 3D workspace, four device status cards, task/process summary and force chart using the reference console hierarchy.

#### Scenario: Display dashboard

- **WHEN** the operator opens the dashboard
- **THEN** a 3D robot workspace and a two-by-two device matrix are visible
- **AND** task/process summary and force chart are visible below them
- **AND** safety-door and emergency-stop states are presented in the global safety bar rather than duplicate large cards

### Requirement: Trustworthy telemetry presentation

The console SHALL display only data exposed by existing controllers and SHALL clearly identify demonstration content.

#### Scenario: Missing hardware feedback

- **GIVEN** a device has no valid feedback
- **WHEN** its status card is displayed
- **THEN** the card shows an unavailable, disconnected or unconfigured state instead of invented online telemetry

#### Scenario: Demonstration force chart

- **WHEN** the demonstration force chart is visible
- **THEN** its title identifies it as demonstration content and not live sensor sampling

### Requirement: Responsive console behavior

The console SHALL remain usable at 1024×640, 1280×800 and 1920×1080.

#### Scenario: Resize the window

- **WHEN** the window is resized to any supported validation size
- **THEN** primary navigation, workflow actions and global safety information remain visible
- **AND** dashboard regions and workflow controls do not overflow their containers
- **AND** page switches produce no binding-loop or OpenGL resource errors

### Requirement: Centralized visual style

Colors, spacing and standard control heights SHALL use shared design tokens and the style rules SHALL be recorded in the system design documentation.

#### Scenario: Review or extend the interface

- **WHEN** a developer adds or modifies a console component
- **THEN** the design documentation provides color, typography, spacing, layout, responsive and safety-state rules
- **AND** QML components use Theme and UiMetrics rather than new hard-coded color values
