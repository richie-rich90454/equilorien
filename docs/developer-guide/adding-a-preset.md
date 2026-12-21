# Adding a responsibility preset

Presets are data, not classes. A preset is a `ResponsibilityProfile` composed
from field declarations, defaults, scheduling/reminder rules, decision metric
names and model binding strings. The registry lives in
`src/Responsibilities/Registry.{h,cpp}`; the profile type is in `Profile.h`; the
model families are in `ModelFamilies.{h,cpp}`.

## How the registry is structured

`TypeRegistry::builtIn()` returns a process-wide singleton built by
`makePresets()`:

- `profiles_` holds every built-in `ResponsibilityProfile`.
- `index_` maps profile id to its position.
- `groups_` holds the four categories (`academic`, `development`,
  `organizational`, `personal`), each with the ids that belong to it.

`makePresets()` uses one local `add` lambda:

```cpp
add(id, displayName, schedulingBehavior, progressBehavior, reminderRules,
    extraFields, extraDefaults, extraBindings, extraMetrics);
```

For every preset it:

1. Derives the category from the id prefix before the first dot
   (`categoryOf("academic.quiz") == "academic"`).
2. Appends the category's base fields from `baseFields(category)`.
3. Appends the preset-specific fields.
4. Starts from `baseDefaults(category)` and merges the preset defaults.
5. Starts from `baseBindings(category)` and appends unique preset bindings.
6. Starts from `baseMetrics(category)` and appends unique preset metrics.

Field helpers already exist (`text`, `longText`, `integerField`, `decimalField`,
`percentage`, `percentagePoints`, `booleanField`, `durationField`, `dateField`,
`dateTimeField`, `listField`, `referenceField`, `enumField`, `ordinalField`), as
do duration shortcuts (`minutes`, `hours`, `days`) and reminder sets per
category.

## Adding a preset

1. Add an `add(...)` call in the matching category block of `makePresets()`.
   Keep the id in the form `<category>.<name>`; the prefix decides the group.
2. Reuse a `FieldValueType` that matches the meaning. Do not use `Text` for a
   percentage or a duration.
3. Only add bindings that are declared (see below).
4. Extend `tests/Responsibilities/RegistryTests.cpp` (counts, category
   membership, field and default expectations) and run the module:

   ```sh
   ctest --test-dir build -R responsibilities --output-on-failure
   ```

Because `groups_` is built from the ids in the constructor, a correctly prefixed
preset appears in its category automatically.

## Composing a custom profile

A custom type is a composed profile with an ordinary string id; it never
becomes a new C++ class.

```cpp
const TypeRegistry& registry = TypeRegistry::builtIn();
ProfileOverrides overrides;
overrides.displayName = "Competition prep";
overrides.fields = { /* extra or replacement FieldDefinition values */ };
overrides.defaults["grade-weight"] = 10.0;
std::optional<ResponsibilityProfile> custom =
    registry.compose("academic.major-assessment", overrides);
```

`compose` calls `composeProfile(base, overrides)` (`Profile.h`). The merge rules
are:

- A field with an existing id replaces the inherited definition in place; a
  new id is appended.
- Defaults and model parameters are merged by key.
- Bindings and decision metrics are appended.
- `inheritsFrom` records the preset the profile derived from.

Custom profiles are versioned. `ProfileStore` is append-only: `registerProfile`
assigns the version, `revise` appends a new record, and historical records keep
the profile version they were validated against (`FieldRecord::profileVersion`).
In the desktop, `ResponsibilityTypeDraft` is the editable form and saving appends
a version rather than overwriting history.

## How a preset's model bindings are resolved

Bindings are opaque strings of the form `<group>.<model>`, for example
`benefit.grade-impact` or `scheduling.fixed-deadline`.

1. `parseModelBinding` (`ModelFamilies.cpp`) splits on exactly one dot. Anything
   malformed (`no dot`, `leading dot`, two dots) is reported as not well formed.
2. `ModelFamilyRegistry::builtIn()` holds the declared families and the
   `bindings_` table built by `declaredBindings()`.
3. `ModelFamilyRegistry::resolve(bindingId)` returns a
   `ModelBindingResolution` with the composed families, `resolved` and a
   `rationale`. An unknown binding comes back with `resolved == false`.
4. `ModelFamilyRegistry::compose(profile)` resolves every binding of a profile
   and returns a `ProfileModelComposition`: unique families in first-declared
   order, per-binding resolutions, and `unresolvedBindings` for anything
   malformed or unknown. Unresolved bindings are reported, never silently
   dropped.

To add a binding, add it to `declaredBindings()` in
`src/Responsibilities/ModelFamilies.cpp` with the families it composes, then
add a case to `tests/Responsibilities/ModelFamilyTests.cpp`.

## Where it is stored

`ResponsibilityProfile` is carried as a record and stored through
`ResponsibilityRepository` (`listProfiles`, `upsertProfile`,
`addProfileVersion`, `listProfileVersions` in
`src/Persistence/Repositories.h`). Profile values per responsibility are stored
separately, so editing a profile does not reinterpret existing records.
