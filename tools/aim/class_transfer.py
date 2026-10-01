"""Explicit class-schema transfer for reviewed detection training recipes.

Retain the checkpoint's feature extraction and box regression. Restore fresh
classification output tensors after loading compatible weights so a new class
never inherits the meaning of an unrelated old numeric class ID.
"""


def validate_class_transfer(parent_names, names, reset, reviewed_parent, policy):
    if reset:
        if not reviewed_parent or policy != 'reset-classifier':
            raise ValueError('Resetting classes requires a reviewed parent recipe with classifier_policy=reset-classifier.')
        if parent_names == names:
            raise ValueError('Class reset was requested but the class schema is unchanged.')
    elif policy == 'reset-classifier':
        raise ValueError('This reviewed recipe requires --reset-classifier.')
    elif reviewed_parent and len(parent_names) == len(names) and parent_names != names:
        raise ValueError('The checkpoint class order differs from the original dataset. Restore its original class names and IDs before improving this model, or prepare an explicit class-reset recipe.')


def load_features_with_fresh_classes(model, weights):
    import torch
    from ultralytics.nn.modules.head import Detect
    head = model.model[-1]
    # Other detector families can implement classification differently. Fail
    # before loading rather than silently preserve incompatible class outputs.
    if type(head) is not Detect:
        raise ValueError('Class reset currently supports standard YOLO Detect heads only.')
    module_names = {id(module): name for name, module in model.named_modules()}
    fresh = {}
    for branch_name in ('cv3', 'one2one_cv3'):
        branch = getattr(head, branch_name, None)
        if branch is None:
            continue
        for scale in branch:
            output = scale[-1]
            if not isinstance(output, torch.nn.Conv2d) or output.out_channels != head.nc:
                raise ValueError('Unsupported classifier layout; no checkpoint weights loaded.')
            prefix = module_names[id(output)]
            for key, tensor in output.state_dict().items():
                fresh[f'{prefix}.{key}'] = tensor.detach().clone()
    if not fresh:
        raise ValueError('No classifier outputs found; no checkpoint weights loaded.')
    model.load(weights)
    model.load_state_dict(fresh, strict=False)
    return sorted(fresh)


def class_reset_trainer():
    # Keep torch/Ultralytics optional for dataset inspection and ordinary tests.
    import json
    from pathlib import Path
    from ultralytics.models.yolo.detect.train import DetectionTrainer

    class ClassResetTrainer(DetectionTrainer):
        def get_model(self, cfg=None, weights=None, verbose=True):
            if weights is None:
                raise ValueError('Class transfer requires the selected parent checkpoint.')
            model = super().get_model(cfg=cfg, weights=None, verbose=verbose)
            reset_keys = load_features_with_fresh_classes(model, weights)
            report = {'policy': 'reset-classifier',
                      'parent_classes': weights.names,
                      'new_classes': self.data['names'],
                      'reset_tensors': reset_keys,
                      'features_and_box_regression': 'compatible checkpoint weights retained'}
            (Path(self.args.project)/'class-transfer.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
            print(f'Class transfer: reset {len(reset_keys)} output tensors; new classes {self.data["names"]}', flush=True)
            return model

    return ClassResetTrainer
